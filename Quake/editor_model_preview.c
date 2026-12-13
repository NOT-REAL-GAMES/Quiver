#include "quakedef.h"
#include "editor_model_preview.h"

typedef struct
{
	char path[MAX_QPATH];
	int skin;
	qmodel_t *model;
	aliashdr_t *header;
} editor_model_preview_asset_t;
static editor_model_preview_asset_t *assets;
static size_t asset_count, asset_capacity;
static editor_map_model_t browser_model = {.modelscale = 1};

void EditorModelPreview_SetBrowserModel (const char *path)
{
	q_strlcpy (browser_model.model, path && strlen (path) < MAX_QPATH ? path : "", sizeof (browser_model.model));
}
void EditorModelPreview_BeginFrame (void)
{
	asset_count = 0;
	/* Brush models have no alias preview. In particular a full map should
	 * not load just because its BSP is highlighted in the browser. */
	if (browser_model.model[0] && q_strcasecmp (COM_FileGetExtension (browser_model.model), "bsp"))
		EditorModelPreview_Prepare (&browser_model);
}
void EditorModelPreview_Clear (void)
{
	free (assets); assets = NULL; asset_count = asset_capacity = 0;
	EditorModelPreview_SetBrowserModel (NULL);
}

void EditorModelPreview_Prepare (const editor_map_model_t *placement)
{
	if (!placement || strlen (placement->model) >= MAX_QPATH || placement->skin < 0) return;
	for (size_t i = 0; i < asset_count; ++i)
		if (assets[i].skin == placement->skin && !strcmp (assets[i].path, placement->model)) return;
	if (asset_count == asset_capacity)
	{
		size_t capacity = asset_capacity ? asset_capacity * 2 : 16;
		if (capacity > MAX_MODELS) return;
		editor_model_preview_asset_t *next = realloc (assets, capacity * sizeof (*next));
		if (!next) return;
		assets = next; asset_capacity = capacity;
	}
	editor_model_preview_asset_t *asset = &assets[asset_count++];
	memset (asset, 0, sizeof (*asset));
	q_strlcpy (asset->path, placement->model, sizeof (asset->path)); asset->skin = placement->skin;
	asset->model = Mod_ForName (placement->model, false);
	if (!asset->model || asset->model->type != mod_alias) return;
	aliashdr_t *header = Mod_Extradata_Exact (asset->model, placement->skin);
	if (!header) return;
	/* Static placements show their first frame. A model with a walk or an
	 * idle must still be visible in the editor, or the world behind it is
	 * mistaken for the model. */
	for (const aliashdr_t *surface = header; surface; surface = surface->nextsurface)
		if (surface->numframes < 1 || surface->numposes < 1 || !surface->radiance_mesh ||
			surface->vertex_buffer == VK_NULL_HANDLE || surface->index_buffer == VK_NULL_HANDLE ||
			((surface->poseverttype == PV_MD5 || surface->poseverttype == PV_MD5_8) && surface->joints_set == VK_NULL_HANDLE)) return;
	asset->header = header;
}

static qboolean EditorModelPreview_View (editor_model_view_t *view, int width, int height, int left, int top, int right, int bottom)
{
	if (!view || width <= 0 || height <= 0 || left < 0 || right > width || left >= right ||
		top < 0 || bottom > height || top >= bottom) return false;
	memset (view, 0, sizeof (*view));
	view->width = width; view->height = height;
	view->left = left; view->top = top; view->right = right; view->bottom = bottom;
	return true;
}

qboolean EditorModelPreview_Perspective (editor_model_view_t *view, int width, int height,
	int left, int top, int right_edge, int bottom, const vec3_t camera, const vec3_t forward,
	const vec3_t right, const vec3_t up, float focal)
{
	if (!EditorModelPreview_View (view, width, height, left, top, right_edge, bottom) || !isfinite (focal) || focal <= 0) return false;
	/* Match the editor's screen coordinates and reversed depth 1/viewZ.
 * Leave clipW=viewZ so the GPU interpolates textures perspectively. */
	const float sx = 2 * focal / width, sy = -2 * focal / height;
	/* The viewport's centre in clip space; the projection is over the window. */
	const float cx = (float)(left + right_edge) / width - 1, cy = (float)(top + bottom) / height - 1;
	for (unsigned a = 0; a < 3; ++a)
	{
		view->projection[a * 4] = sx * right[a] + cx * forward[a];
		view->projection[a * 4 + 1] = sy * up[a] + cy * forward[a];
		view->projection[a * 4 + 3] = forward[a];
		view->projection[12] -= (sx * right[a] + cx * forward[a]) * camera[a];
		view->projection[13] -= (sy * up[a] + cy * forward[a]) * camera[a];
		view->projection[15] -= forward[a] * camera[a];
	}
	view->projection[14] = 1; /* near plane is one world unit */
	return true;
}

qboolean EditorModelPreview_Ortho (editor_model_view_t *view, int width, int height,
	int left, int top, int right, int bottom, const vec3_t center, int horizontal, int vertical, int depth, float zoom)
{
	if (!EditorModelPreview_View (view, width, height, left, top, right, bottom) || !isfinite (zoom) || zoom <= 0 ||
		horizontal < 0 || horizontal > 2 || vertical < 0 || vertical > 2 || depth < 0 || depth > 2 ||
		horizontal == vertical || horizontal == depth || vertical == depth) return false;
	view->projection[horizontal * 4] = 2 * zoom / width;
	view->projection[vertical * 4 + 1] = -2 * zoom / height;
	view->projection[depth * 4 + 2] = 1.f / 33554432.f;
	view->projection[12] = (float)(left + right) / width - 1 - 2 * zoom * center[horizontal] / width;
	view->projection[13] = (float)(top + bottom) / height - 1 + 2 * zoom * center[vertical] / height;
	view->projection[14] = .5f; view->projection[15] = 1;
	return true;
}

static const editor_model_preview_asset_t *EditorModelPreview_Find (const editor_map_model_t *placement)
{
	for (size_t i = 0; i < asset_count; ++i)
	{
		const editor_model_preview_asset_t *asset = &assets[i];
		if (asset->skin != placement->skin || strcmp (asset->path, placement->model)) continue;
		if (asset->header && asset->model && !asset->model->needload && !strcmp (asset->model->name, asset->path)) return asset;
		break;
	}
	return NULL;
}

static qboolean EditorModelPreview_DrawAsset (cb_context_t *cbx, const editor_model_preview_asset_t *asset,
	const editor_map_model_t *placement, const editor_model_view_t *view, qboolean clear_depth)
{
	const VkRect2D scissor = {{view->left, view->top}, {view->right - view->left, view->bottom - view->top}};
	if (clear_depth)
	{
		/* The map scene has already drawn. Only reset depth under this preview. */
		const VkClearAttachment depth = {.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT, .clearValue.depthStencil = {0, 0}};
		const VkClearRect area = {scissor, 0, 1};
		vkCmdClearAttachments (cbx->cb, 1, &depth, 1, &area);
	}
	vkCmdSetScissor (cbx->cb, 0, 1, &scissor);
	qboolean drawn = R_DrawEditorAlias (cbx, asset->model, asset->header, placement, view->projection);
	/* The alias layout has a larger push range than the canvas. Rebind first,
	 * then restore the full canvas projection and viewport explicitly. */
	R_BindGraphicsPipeline (cbx, PIPELINE_BASIC_BLEND);
	cbx->current_canvas = CANVAS_NONE; GL_SetCanvas (cbx, CANVAS_DEFAULT);
	const VkRect2D full = {{0, 0}, {view->width, view->height}};
	vkCmdSetScissor (cbx->cb, 0, 1, &full);
	return drawn;
}

qboolean EditorModelPreview_Draw (cb_context_t *cbx, const editor_map_model_t *placement,
	const editor_model_view_t *view)
{
	if (!cbx || !placement || !view || cbx->subpass_type != SUBPASS_UI) return false;
	const editor_model_preview_asset_t *asset = EditorModelPreview_Find (placement);
	return asset && EditorModelPreview_DrawAsset (cbx, asset, placement, view, false);
}

qboolean EditorModelPreview_DrawBrowser (cb_context_t *cbx, int left, int top, int right, int bottom)
{
	if (!cbx || cbx->subpass_type != SUBPASS_UI || !browser_model.model[0]) return false;
	const editor_model_preview_asset_t *asset = EditorModelPreview_Find (&browser_model);
	if (!asset) return false;

	vec3_t center, half_size;
	for (int axis = 0; axis < 3; ++axis)
	{
		const float low = asset->model->mins[axis], high = asset->model->maxs[axis];
		if (!isfinite (low) || !isfinite (high) || high < low) return false;
		center[axis] = (low + high) * 0.5f;
		half_size[axis] = (high - low) * 0.5f;
	}
	const float radius = sqrtf (DotProduct (half_size, half_size));
	if (!isfinite (radius)) return false;

	/* Frame the bounding sphere with room to see a model's shape on either
	 * side of its facing direction, including unusually tall or wide models. */
	vec3_t angles = {16, 155, 0}, camera, forward, right_axis, up;
	AngleVectors (angles, forward, right_axis, up);
	VectorMA (center, -q_max (2.7f * radius, radius + 2.0f), forward, camera);
	const float focal = 0.9f * q_min (right - left, bottom - top);
	editor_model_view_t view;
	if (!EditorModelPreview_Perspective (&view, glwidth, glheight, left, top, right, bottom, camera, forward, right_axis, up, focal)) return false;
	return EditorModelPreview_DrawAsset (cbx, asset, &browser_model, &view, true);
}
