/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Node markers for the editor's views. See editor_node_markers.h. */
#include "editor_node_markers.h"
#include "editor_map.h"
#include <stdio.h>

#include <ctype.h>
#include <math.h>
#include <string.h>

static bool AliasModelPath (const char *path)
{
	const char *suffix = strrchr (path, '.');
	char extension[9];
	const size_t length = suffix ? strlen (suffix) : 0;
	if (!length || length >= sizeof (extension)) return false;
	for (size_t i = 0; i <= length; ++i) extension[i] = (char)tolower ((unsigned char)suffix[i]);
	return !strcmp (extension, ".mdl") || !strcmp (extension, ".md3") || !strcmp (extension, ".md5mesh") || !strcmp (extension, ".mdx");
}

size_t EditorNodeMarkers_Build (const editor_document_t *doc, editor_node_id_t selected, editor_node_marker_t *out, size_t max)
{
	size_t count = 0;
	if (!doc || !out) return 0;
	for (size_t i = 0; i < doc->num_nodes && count < max; ++i)
	{
		const editor_node_t			   *node = &doc->nodes[i];
		const editor_comp_transform_t *xf = EditorNode_GetComponent (node, EDITOR_COMP_TRANSFORM);
		if (!xf) continue;
		editor_node_marker_t *m = &out[count++];
		memset (m, 0, sizeof (*m));
		m->id = node->id;
		m->selected = selected != EDITOR_NODE_NONE && node->id == selected;
		memcpy (m->origin, xf->origin, sizeof (m->origin));
		memcpy (m->pivot, xf->origin, sizeof (m->pivot));
		memcpy (m->angles, xf->angles, sizeof (m->angles));
		const editor_comp_model_t *model = EditorNode_GetComponent (node, EDITOR_COMP_MODEL);
		m->scale = model && AliasModelPath (model->path) ? EditorNode_ModelScale (xf->scale) : 1.0f;
		if (model)
		{
			snprintf (m->model, sizeof (m->model), "%s", model->path);
			m->has_box = true;
			for (int k = 0; k < 3; ++k)
			{
				m->mins[k] = m->scale * model->mins[k];
				m->maxs[k] = m->scale * model->maxs[k];
				m->has_box &= isfinite (m->mins[k]) && isfinite (m->maxs[k]) && m->mins[k] < m->maxs[k];
			}
			if (m->has_box)
			{
				const double angles[3] = {xf->angles[0], xf->angles[1], xf->angles[2]};
				double axes[3][3];
				EditorMap_ModelAxes (angles, axes);
				for (int a = 0; a < 3; ++a)
					for (int b = 0; b < 3; ++b) m->box_axes[a][b] = (float)axes[a][b];
			}
		}
		const editor_comp_physics_joint_t *joint = EditorNode_GetComponent (node, EDITOR_COMP_PHYSICS_JOINT);
		m->grabbable = joint && EditorNode_GetComponent (node, EDITOR_COMP_INTERACTABLE);
		if (joint && (joint->type == EDITOR_JOINT_REVOLUTE || joint->type == EDITOR_JOINT_PRISMATIC))
		{
			m->slides = joint->type == EDITOR_JOINT_PRISMATIC;
			const float length = sqrtf (joint->axis[0] * joint->axis[0] + joint->axis[1] * joint->axis[1] + joint->axis[2] * joint->axis[2]);
			for (int k = 0; k < 3; ++k)
			{
				m->pivot[k] = xf->origin[k] + joint->anchor[k];
				m->axis[k] = length > 1e-6f ? joint->axis[k] / length : (k == 2 ? 1.0f : 0.0f);
			}
		}
	}
	return count;
}

void EditorNodeMarkers_BoxCorners (const editor_node_marker_t *m, const float origin[3], float corners[8][3])
{
	for (int i = 0; i < 8; ++i)
	{
		const float x = (i & 1) ? m->maxs[0] : m->mins[0];
		const float y = (i & 2) ? m->maxs[1] : m->mins[1];
		const float z = (i & 4) ? m->maxs[2] : m->mins[2];
		for (int k = 0; k < 3; ++k)
			corners[i][k] = origin[k] + x * m->box_axes[0][k] + y * m->box_axes[1][k] + z * m->box_axes[2][k];
	}
}

/* Clip a line to axis-aligned bounds in the coordinates of the box. A
 * lower limit of zero clips a ray, and -INFINITY keeps the whole line. */
static bool LineBounds (const float start[3], const float direction[3], const float mins[3], const float maxs[3], float near, float *distance)
{
	float far = INFINITY;
	for (int k = 0; k < 3; ++k)
	{
		const float d = direction[k], low = mins[k] - start[k], high = maxs[k] - start[k];
		if (fabsf (d) < 1e-12f)
		{
			if (low > 0 || high < 0) return false; /* beside the slab, going along it */
			continue;
		}
		float t0 = low / d, t1 = high / d;
		if (t0 > t1)
		{
			const float t = t0;
			t0 = t1;
			t1 = t;
		}
		if (t0 > near) near = t0;
		if (t1 < far) far = t1;
		if (near > far) return false;
	}
	if (distance) *distance = near;
	return true;
}

static bool ModelLineBounds (const editor_node_marker_t *m, const float start[3], const float direction[3], float near, float *distance)
{
	float local_start[3], local_direction[3];
	for (int a = 0; a < 3; ++a)
	{
		local_start[a] = local_direction[a] = 0;
		for (int b = 0; b < 3; ++b)
		{
			local_start[a] += (start[b] - m->origin[b]) * m->box_axes[a][b];
			local_direction[a] += direction[b] * m->box_axes[a][b];
		}
	}
	return LineBounds (local_start, local_direction, m->mins, m->maxs, near, distance);
}

bool EditorNodeMarkers_RayBox (const float start[3], const float dir[3], const float center[3], float half, float *distance)
{
	const float length = sqrtf (dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
	if (!(length > 1e-8f) || !(half > 0)) return false;
	float direction[3], mins[3], maxs[3];
	for (int k = 0; k < 3; ++k)
	{
		direction[k] = dir[k] / length;
		mins[k] = center[k] - half;
		maxs[k] = center[k] + half;
	}
	return LineBounds (start, direction, mins, maxs, 0, distance);
}

int EditorNodeMarkers_Pick3D (const editor_node_marker_t *markers, size_t count, const float start[3], const float dir[3], float min_half, float half_per_unit,
	float *distance)
{
	const float length = sqrtf (dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
	if (!markers || !(length > 1e-8f)) return -1;
	int	  best = -1;
	float best_t = INFINITY;
	const float direction[3] = {dir[0] / length, dir[1] / length, dir[2] / length};
	for (size_t i = 0; i < count; ++i)
	{
		const editor_node_marker_t *m = &markers[i];
		const float *c = m->origin;
		const float	 along = ((c[0] - start[0]) * dir[0] + (c[1] - start[1]) * dir[1] + (c[2] - start[2]) * dir[2]) / length;
		if (along <= 0) continue;
		const float half = fmaxf (min_half, along * half_per_unit);
		float t = INFINITY, box_t;
		EditorNodeMarkers_RayBox (start, dir, c, half, &t);
		if (m->has_box && m->scale != 1.0f && ModelLineBounds (m, start, direction, 0, &box_t)) t = fminf (t, box_t);
		if (t < best_t)
		{
			best_t = t;
			best = (int)i;
		}
	}
	if (best >= 0 && distance) *distance = best_t;
	return best;
}

static float ProjectedBoxDistanceSq (const editor_node_marker_t *m, int h, int v, float x, float y)
{
	const int depth = 3 - h - v;
	float start[3], direction[3] = {0};
	start[h] = x;
	start[v] = y;
	start[depth] = m->origin[depth];
	direction[depth] = 1;
	if (ModelLineBounds (m, start, direction, -INFINITY, NULL)) return 0;

	/* A miss through the box lies outside its footprint. The nearest
	 * point on that footprint is on one of the projected edges. */
	float corners[8][3], best = INFINITY;
	EditorNodeMarkers_BoxCorners (m, m->origin, corners);
	for (int i = 0; i < 8; ++i)
		for (int bit = 1; bit < 8; bit <<= 1)
		{
			if (i & bit) continue;
			const float dx = x - corners[i][h], dy = y - corners[i][v];
			const float ex = corners[i | bit][h] - corners[i][h], ey = corners[i | bit][v] - corners[i][v];
			const float length = ex * ex + ey * ey;
			const float t = length > 0 ? fmaxf (0, fminf (1, (dx * ex + dy * ey) / length)) : 0;
			const float sx = dx - t * ex, sy = dy - t * ey;
			best = fminf (best, sx * sx + sy * sy);
		}
	return best;
}

int EditorNodeMarkers_Pick2D (const editor_node_marker_t *markers, size_t count, int h, int v, float x, float y, float radius, float *distance2)
{
	if (!markers || h < 0 || h > 2 || v < 0 || v > 2 || h == v) return -1;
	int	  best = -1;
	float best_d = radius * radius;
	float best_center = INFINITY;
	for (size_t i = 0; i < count; ++i)
	{
		const editor_node_marker_t *m = &markers[i];
		const float dx = m->origin[h] - x, dy = m->origin[v] - y, center = dx * dx + dy * dy;
		float d = center;
		if (m->has_box && m->scale != 1.0f) d = fminf (d, ProjectedBoxDistanceSq (m, h, v, x, y));
		if (d < best_d || (d == best_d && center <= best_center))
		{
			best_d = d;
			best_center = center;
			best = (int)i;
		}
	}
	if (best >= 0 && distance2) *distance2 = best_d;
	return best;
}
