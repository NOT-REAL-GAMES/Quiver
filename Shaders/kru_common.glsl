#ifndef KRU_COMMON_GLSL
#define KRU_COMMON_GLSL

layout (set = 0, binding = 0) uniform sampler2D kru_current_color;
layout (set = 0, binding = 1) uniform sampler2D kru_current_depth;
layout (set = 0, binding = 2) uniform sampler2D kru_current_motion;
layout (set = 0, binding = 3) uniform sampler2D kru_history_color;
layout (set = 0, binding = 4) uniform sampler2D kru_history_stats;
layout (set = 0, binding = 5) uniform sampler2D kru_history_geometry;

layout (push_constant) uniform KruParameters
{
	ivec2 render_size;
	ivec2 output_size;
	vec2  jitter;
	uint  use_history;
	uint  flags;
	vec2  depth_params;
	float attached_depth; // reversed Z at and above which a surface rides with the view; 0 for none
	float unused;
	vec4  viewport; // the scene's rectangle, in output pixels
	mat4  previous_to_current; // unjittered clip space, last frame to this one
}
kru;

const uint KRU_LINEAR_COLOR = 1u;
const uint KRU_LINEAR_DEPTH = 2u;
const uint KRU_TEMPORAL_TENT = 4u;
const uint KRU_TENT_BASE_ONLY = 8u;
const uint KRU_SPATIAL_TENT = 16u;
const uint64_t KRU_NO_WINNER = ~uint64_t (0);

bool KruFinite (float value)
{
	return !isnan (value) && !isinf (value);
}

bool KruFinite (vec2 value)
{
	return !any (isnan (value)) && !any (isinf (value));
}

vec3 KruDecodeColor (vec3 color)
{
	if ((kru.flags & KRU_LINEAR_COLOR) != 0u)
		return color;
	return pow (max (color, vec3 (0.0)), vec3 (2.2));
}

float KruDecodeDepth (float depth)
{
	if (!KruFinite (depth))
		return kru.depth_params.y;
	if ((kru.flags & KRU_LINEAR_DEPTH) != 0u)
		return depth;
	// Quiver's reversed infinite perspective stores near / view depth.
	return min (kru.depth_params.x / max (depth, 1.0e-8), kru.depth_params.y);
}

// Where the surface under a history pixel is in this frame. The stored depth
// gives the camera's share exactly, so a change of turning speed does not move
// the prediction. Only the surface's own motion, geometry.yz, is assumed to
// continue as it was.
bool KruForward (vec2 position, vec4 geometry, out vec2 moved)
{
	moved = position + geometry.yz;
	const float depth = kru.depth_params.x / max (geometry.x, 1.0e-8);
	if (kru.attached_depth > 0.0 && depth >= kru.attached_depth)
		return KruFinite (moved);
	const vec4 clip = kru.previous_to_current * vec4 (2.0 * (position - kru.viewport.xy) / kru.viewport.zw - 1.0, depth, 1.0);
	if (!(clip.w > 0.0))
		return false;
	moved = (clip.xy / clip.w * 0.5 + 0.5) * kru.viewport.zw + kru.viewport.xy + geometry.yz;
	return KruFinite (moved);
}

#endif
