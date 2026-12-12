/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The alpha test of cutout textures ('{' textures, fence materials). Every
 * pass that draws or prepasses such a surface asks here, so that they all cut
 * the same holes to the pixel.
 *
 * Where the texture is magnified, the four texels around the point are
 * blended by hand: textureGather does not filter, so the edge of a hole is a
 * smooth line through the texels even when textures are drawn unfiltered,
 * rather than steps the size of a texel. At a distance the mip's alpha is the
 * fraction of the footprint covered by the cutout. */
#ifndef QUIVER_CUTOUT_GLSL
#define QUIVER_CUTOUT_GLSL

const float CUTOUT_KEEP = 0.666;

/* filtered is the alpha the caller already sampled at uv. */
bool Cutout_Keep (sampler2D tex, vec2 uv, float filtered)
{
	float lod = textureQueryLod (tex, uv).y;
	if (lod > 0.0)
	{
		/* Spread the coverage over a 2x2 pixel quad, breaking ties within
		 * each quarter with interleaved gradient noise. The depth and color
		 * passes agree even if they use different MSAA sample counts. */
		ivec2 pixel = ivec2 (gl_FragCoord.xy);
		int order = ((pixel.x ^ pixel.y) & 1) * 2 + (pixel.y & 1);
		float noise = fract (52.9829189 * fract (dot (vec2 (pixel >> 1), vec2 (0.06711056, 0.00583715))));
		float threshold = (float (order) + noise) * 0.25;
		return filtered > mix (CUTOUT_KEEP, threshold, smoothstep (0.0, 1.0, lod));
	}
	vec2 f = fract (uv * vec2 (textureSize (tex, 0)) - 0.5);
	/* x: (left, below), y: (right, below), z: (right, above), w: (left, above),
	 * where above is the lower row of texels. */
	vec4 a = textureGather (tex, uv, 3);
	return mix (mix (a.w, a.z, f.x), mix (a.x, a.y, f.x), f.y) >= CUTOUT_KEEP;
}

#endif
