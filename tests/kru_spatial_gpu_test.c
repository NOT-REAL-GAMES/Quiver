/* Exercise the production KRU preparation kernels. Neither dimension is a
 * multiple of eight, so the final workgroups also check the tile barriers. */
#include "kru_gpu_test.h"

enum { W = 11, H = 9, N = W * H, R = 2 * W, T = 2 * H };
enum { DEPTH, MOTION, ID, CAPTURED, OBJECTS, COLOR, LIGHT, SURFACE, IMAGES };
typedef struct
{
	float matrix[16], jitter[2];
	int32_t raster[2], viewport[4];
	uint32_t previous_valid;
	float attached_depth;
	uint32_t object_count, first_dynamic_token;
} push_t;
typedef struct
{
	float matrix[16];
	uint32_t token[4];
} object_t;
_Static_assert (sizeof (push_t) == 112 && sizeof (object_t) == 80, "KRU motion layout");

static void check (double got, double expected, double tolerance, const char *what, int i)
{
	if (!(fabs (got - expected) <= tolerance))
	{
		fprintf (stderr, "%s at %d,%d expected %.9g got %.9g\n", what, i % W, i / W, expected, got);
		exit (1);
	}
}

static double tent (float color[][4], int x, int y, int channel)
{
	double sum = 0;
	for (int j = -1; j <= 2; ++j)
		for (int i = -1; i <= 2; ++i)
		{
			const int a = (int)fmax (0, fmin (R - 1, 2 * x + i));
			const int b = (int)fmax (0, fmin (T - 1, 2 * y + j));
			const double wx = (1 - fabs ((i - 0.5) / 2)) / 2;
			const double wy = (1 - fabs ((j - 0.5) / 2)) / 2;
			sum += wx * wy * pow (color[b * R + a][channel], 2.2);
		}
	return sum;
}

static void translation (float matrix[16], const push_t *p, float x, float y)
{
	matrix[0] = matrix[5] = matrix[10] = matrix[15] = 1;
	matrix[12] = 2 * (x - p->jitter[0]) / p->viewport[2];
	matrix[13] = 2 * (y - p->jitter[1]) / p->viewport[3];
}

static float raster_jitter (int sample, int radix)
{
	float value = 0, weight = 1;
	for (; sample; sample /= radix)
	{
		weight /= radix;
		value += weight * (sample % radix);
	}
	return 2 * value - 1;
}

static void exercise (const char *path, bool tracked)
{
	const VkImageUsageFlags input = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	const VkImageUsageFlags output = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	test_image_t images[IMAGES] = {
		[DEPTH] = make_image (R, T, VK_FORMAT_R32_SFLOAT, input),
		[MOTION] = make_image (W, H, VK_FORMAT_R16G16B16A16_SFLOAT, output),
		[ID] = make_image (R, T, VK_FORMAT_R32G32_UINT, input),
		[CAPTURED] = make_image (R, T, VK_FORMAT_R32_SFLOAT, input),
		[COLOR] = make_image (R, T, VK_FORMAT_R32G32B32A32_SFLOAT, input),
		[LIGHT] = make_image (W, H, VK_FORMAT_R16G16B16A16_SFLOAT, output),
		[SURFACE] = make_image (W, H, VK_FORMAT_R32_SFLOAT, output),
	};
	const int row = 4 * R;
	float color[R * T][4], depth[R * T], captured[R * T];
	uint32_t id[R * T][2] = {0};
	for (int i = 0; i < R * T; ++i)
	{
		color[i][0] = (float)((i * 167) % 251) / 250;
		color[i][1] = i == 0 || i == row + 3 || i == R * T - 1;
		color[i][2] = i < R * 8 ? 0.5f : 1.5f; /* display headroom above white */
		color[i][3] = 1;
		depth[i] = 0.125f;
		id[i][0] = 1;
	}
	/* At y=2, the central samples at x=1 split 3:1, at x=2 tie on
	 * reversed depth, and at x=3 split 1:3 by ID despite equal depths. */
	depth[row + 2] = depth[row + R + 4] = depth[row + R + 5] = 0.625f;
	id[row + 7][0] = id[row + R + 6][0] = id[row + R + 7][0] = 100;
	for (int j = 0; j < 2; ++j)
		for (int i = 0; i < 2; ++i)
		{
			id[row + j * R + 8 + i][0] = 101; /* missing transform */
			depth[row + j * R + 12 + i] = 0.75f; /* attached */
			depth[row + j * R + 14 + i] = 0; /* sky */
		}
	memcpy (captured, depth, sizeof (captured));
	captured[row + 10] = 0.5f;
	upload_image (&images[COLOR], color, sizeof (color));
	upload_image (&images[DEPTH], depth, sizeof (depth));
	upload_image (&images[CAPTURED], captured, sizeof (captured));
	upload_image (&images[ID], id, sizeof (id));

	VkDeviceMemory memory;
	VkBuffer buffer = buffer_of (sizeof (object_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &memory);
	const VkDescriptorBufferInfo storage = {buffer, 0, sizeof (object_t)};
	VkDescriptorSetLayoutBinding bindings[IMAGES];
	VkDescriptorImageInfo descriptors[IMAGES];
	VkWriteDescriptorSet writes[IMAGES];
	VkSampler nearest = sampler_clamp (VK_FILTER_NEAREST);
	uint32_t count = 0;
	for (int i = 0; i < IMAGES; ++i)
	{
		if (!tracked && i >= ID && i <= OBJECTS) continue;
		const bool write = i == MOTION || i == LIGHT || i == SURFACE;
		const VkDescriptorType type = i == OBJECTS ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER :
			write ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		bindings[count] = (VkDescriptorSetLayoutBinding){count, type, 1, VK_SHADER_STAGE_COMPUTE_BIT, NULL};
		descriptors[count] = (VkDescriptorImageInfo){write ? VK_NULL_HANDLE : nearest, images[i].view, VK_IMAGE_LAYOUT_GENERAL};
		writes[count] = (VkWriteDescriptorSet){.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = count,
			.descriptorType = type, .descriptorCount = 1, .pImageInfo = &descriptors[count], .pBufferInfo = &storage};
		++count;
	}
	VkDescriptorSetLayout set_layout;
	OK (vkCreateDescriptorSetLayout (dev, &(VkDescriptorSetLayoutCreateInfo){.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
		.bindingCount = count, .pBindings = bindings}, NULL, &set_layout));
	const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4},
		{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 3}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}};
	VkDescriptorPool descriptor_pool;
	OK (vkCreateDescriptorPool (dev, &(VkDescriptorPoolCreateInfo){.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.maxSets = 1, .poolSizeCount = 3, .pPoolSizes = sizes}, NULL, &descriptor_pool));
	VkDescriptorSet set;
	OK (vkAllocateDescriptorSets (dev, &(VkDescriptorSetAllocateInfo){.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool = descriptor_pool, .descriptorSetCount = 1, .pSetLayouts = &set_layout}, &set));
	for (uint32_t i = 0; i < count; ++i) writes[i].dstSet = set;
	vkUpdateDescriptorSets (dev, count, writes, 0, NULL);
	const VkPushConstantRange range = {VK_SHADER_STAGE_COMPUTE_BIT, 0, tracked ? sizeof (push_t) : 104};
	VkPipelineLayout layout;
	OK (vkCreatePipelineLayout (dev, &(VkPipelineLayoutCreateInfo){.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
		.setLayoutCount = 1, .pSetLayouts = &set_layout, .pushConstantRangeCount = 1, .pPushConstantRanges = &range}, NULL, &layout));

	for (VkBool32 tiled = 0; tiled <= 1; ++tiled)
	{
		const VkSpecializationMapEntry entry = {0, 0, sizeof (tiled)};
		const VkSpecializationInfo specialization = {1, &entry, sizeof (tiled), &tiled};
		const VkPipeline pipeline = test_pipeline_specialized (layout, path, &specialization);
		for (int frame = 0; frame < 3 + 16; ++frame)
		{
			/* After the cut, camera move and locked view, project each phase
			 * of a stationary view without the stationary-camera shortcut. */
			const bool jitter_only = frame >= 3;
			const int state = jitter_only ? 1 : frame;
			const int phase = jitter_only ? frame - 2 : frame + 1;
			push_t p = {.raster = {R, T}, .viewport = {1, 1, R - 2, T - 2},
				.jitter = {raster_jitter (phase, 2), raster_jitter (phase, 3)},
				.previous_valid = state, .attached_depth = 0.7f, .object_count = 1, .first_dynamic_token = 100};
			translation (p.matrix, &p, jitter_only ? 0 : 1, jitter_only ? 0 : -0.5f);
			object_t object = {.token = {100}};
			translation (object.matrix, &p, 2, -1);
			void *mapped;
			OK (vkMapMemory (dev, memory, 0, sizeof (object), 0, &mapped));
			memcpy (mapped, &object, sizeof (object));
			vkUnmapMemory (dev, memory);

			VkCommandBuffer cmd = begin ();
			vkCmdBindPipeline (cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
			vkCmdBindDescriptorSets (cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, NULL);
			vkCmdPushConstants (cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, range.size, &p);
			vkCmdDispatch (cmd, (W + 7) / 8, (H + 7) / 8, 1);
			run (cmd);
			uint16_t light[N][4], motion[N][4];
			float surface[N];
			read_image (&images[MOTION], motion, sizeof (motion));
			const int at = 2 * W;
			if (jitter_only)
			{
				check (read_half (motion[at + 1][0]), 0, 0.00001, "stationary X", at + 1);
				check (read_half (motion[at + 1][1]), 0, 0.00001, "stationary Y", at + 1);
				continue;
			}
			read_image (&images[LIGHT], light, sizeof (light));
			read_image (&images[SURFACE], surface, sizeof (surface));
			for (int i = 0; i < N; ++i)
				for (int c = 0; c < 3; ++c)
					check (read_half (light[i][c]), tent (color, i % W, i / W, c), c == 2 ? 0.002 : 0.0005, "linear tent", i);
			check (surface[at + 1], 0.125, 0, "majority", at + 1);
			check (surface[at + 2], 0.625, 0, "closer on ties", at + 2);
			check (surface[at + 7], 0, 0, "sky", at + 7);
			check (read_half (light[at + 1][3]), 0.75, 0, "depth coverage", at + 1);
			check (read_half (light[at + 2][3]), 0.5, 0, "split coverage", at + 2);
			check (read_half (light[at + 3][3]), tracked ? 0.75 : 1, 0, "token coverage", at + 3);
			check (read_half (motion[0][0]), 65504, 0, "outside viewport", 0);
			check (read_half (motion[at + 1][0]), state == 1 ? 0.5 : 0, 0.001, "camera X", at + 1);
			check (read_half (motion[at + 1][1]), state == 1 ? -0.25 : 0, 0.001, "camera Y", at + 1);
			check (read_half (motion[at + 6][0]), 0, 0, "attached", at + 6);
			if (tracked && state)
			{
				check (read_half (motion[at + 3][0]), 1, 0.001, "object X", at + 3);
				check (read_half (motion[at + 3][1]), -0.5, 0.001, "object Y", at + 3);
				check (read_half (motion[at + 3][2]), state == 1 ? 0.5 : 1, 0.001, "own X", at + 3);
				check (read_half (motion[at + 3][3]), state == 1 ? -0.25 : -0.5, 0.001, "own Y", at + 3);
				check (read_half (motion[at + 4][0]), 65504, 0, "untracked token", at + 4);
				check (read_half (motion[at + 5][0]), 65504, 0, "receiver mismatch", at + 5);
			}
		}
		vkDestroyPipeline (dev, pipeline, NULL);
	}
	vkDestroyPipelineLayout (dev, layout, NULL);
	vkDestroyDescriptorPool (dev, descriptor_pool, NULL);
	vkDestroyDescriptorSetLayout (dev, set_layout, NULL);
	vkDestroySampler (dev, nearest, NULL);
	vkDestroyBuffer (dev, buffer, NULL);
	vkFreeMemory (dev, memory, NULL);
	for (int i = 0; i < IMAGES; ++i)
		if (i != OBJECTS) free_image (&images[i]);
}

int main (int argc, char **argv)
{
	assert (argc == 3 || (argc == 4 && strcmp (argv[3], "--gated") == 0));
	if (argc == 4 && !getenv ("QUIVER_TEST_VULKAN")) return 77;
	setup ();
	exercise (argv[1], false);
	exercise (argv[2], true);
	vkDestroySampler (dev, sampler, NULL);
	vkDestroyCommandPool (dev, pool, NULL);
	vkDestroyDevice (dev, NULL);
	puts ("PASS: spatial KRU preparation, direct and tiled, with camera and rigid-object motion");
	return 0;
}
