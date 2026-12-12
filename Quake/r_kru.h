#ifndef R_KRU_H
#define R_KRU_H

typedef enum
{
	KRU_TENT_OFF,
	KRU_TENT_SPATIAL,
	KRU_TENT_TEMPORAL
} kru_tent_mode_t;

typedef struct
{
	float inverse_view_projection[16];
	float previous_view_projection[16];
	float previous_to_current[16]; /* unjittered clip space; identity without a previous frame */
	float jitter[2];
	uint32_t phase;
	int32_t viewport[4];
	float near_plane;
	qboolean previous_valid;
	qboolean stationary;
} kru_camera_t;

/* The view model is drawn into this part of the depth range, in front of the
 * world. KRU keeps what is there with the view, not with the world. */
#define R_VIEWMODEL_MIN_DEPTH 0.7f

#define R_KRU_JITTER_PHASES 16u
#define R_KRU_MAX_OBJECT_MOTIONS 8192u
typedef struct
{
	float current_to_previous[16];
	uint32_t token;
	uint32_t padding[3];
} kru_object_motion_t;

qboolean R_KRU_Active (void);
const kru_camera_t *R_KRU_GetCamera (uint32_t frame);
void R_KRU_InvalidateCamera (void);
uint32_t R_KRU_TrackObject (const entity_t *entity, const void *geometry, const float transform[16], int pose_a, int pose_b, float blend);
void R_KRU_RecordObjectDraw (uint32_t object, uint32_t token);
uint32_t R_KRU_CopyObjectMotions (uint32_t frame, kru_object_motion_t *out, uint32_t capacity, uint32_t *first_dynamic_token);

qboolean R_KRU_Create (VkImageView scene, VkImage depth, VkImageView depth_view, int render_width, int render_height, int width, int height, kru_tent_mode_t mode);
kru_tent_mode_t R_KRU_TentMode (void);
void R_KRU_ResetHistory (void);
void R_KRU_Destroy (void);
void R_KRU_Record (cb_context_t *cbx, VkImage scene, uint32_t frame, qboolean allow_history);
VkDescriptorSet R_KRU_DisplaySet (uint32_t frame);
VkQueryPool GL_GPUKRUQueries (uint32_t *first_query);
void GL_KRURecorded (const kru_camera_t *camera, qboolean use_history);
bool VID_KRURequested (void);
kru_tent_mode_t VID_KRUTentPreference (void);
void VID_SelectKRUTent (qboolean enabled);
extern cvar_t r_kru_tent;

#endif
