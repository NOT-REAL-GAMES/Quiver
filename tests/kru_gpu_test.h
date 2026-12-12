#ifndef KRU_GPU_TEST_H
#define KRU_GPU_TEST_H

/* Deterministic fixtures for the production upscaling shaders. */
#include <vulkan/vulkan.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The shared fixture setup needs two extra device features for these shaders. */
static VkResult create_atomic_device (VkPhysicalDevice physical, const VkDeviceCreateInfo *info,
	const VkAllocationCallbacks *allocator, VkDevice *device)
{
	const char *extension = VK_KHR_SHADER_ATOMIC_INT64_EXTENSION_NAME;
	uint32_t count = 0;
	VkResult result = vkEnumerateDeviceExtensionProperties (physical, NULL, &count, NULL);
	if (result != VK_SUCCESS)
		return result;
	VkExtensionProperties *extensions = calloc (count, sizeof (*extensions));
	if (count && !extensions)
		return VK_ERROR_OUT_OF_HOST_MEMORY;
	result = vkEnumerateDeviceExtensionProperties (physical, NULL, &count, extensions);
	bool available = false;
	for (uint32_t i = 0; result == VK_SUCCESS && i < count; ++i)
		available |= strcmp (extensions[i].extensionName, extension) == 0;
	free (extensions);
	if (result != VK_SUCCESS)
		return result;
	VkPhysicalDeviceShaderAtomicInt64Features atomic = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_INT64_FEATURES};
	VkPhysicalDeviceFeatures2 features = {
		.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &atomic};
	if (available)
		vkGetPhysicalDeviceFeatures2 (physical, &features);
	if (!available || !features.features.shaderInt64 || !atomic.shaderBufferInt64Atomics ||
		!features.features.shaderStorageImageExtendedFormats)
	{
		puts ("SKIP: Vulkan device lacks KRU storage image or buffer int64 atomic support");
		exit (77);
	}
	const VkPhysicalDeviceFeatures enabled = {.shaderInt64 = VK_TRUE, .shaderStorageImageExtendedFormats = VK_TRUE};
	atomic.shaderSharedInt64Atomics = VK_FALSE;
	VkDeviceCreateInfo request = *info;
	request.pNext = &atomic;
	request.pEnabledFeatures = &enabled;
	request.enabledExtensionCount = 1;
	request.ppEnabledExtensionNames = &extension;
	return vkCreateDevice (physical, &request, allocator, device);
}

#define vkCreateDevice create_atomic_device
#include "volume_gpu_test.h"
#undef vkCreateDevice

typedef struct
{
	VkImage image;
	VkImageView view;
	VkDeviceMemory memory;
	VkExtent3D extent;
} test_image_t;

static const VkImageSubresourceRange one_color_level = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

static test_image_t make_image (uint32_t width, uint32_t height, VkFormat format, VkImageUsageFlags usage)
{
	test_image_t image = {.extent = {width, height, 1}};
	const VkImageCreateInfo info = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
		.imageType = VK_IMAGE_TYPE_2D, .format = format, .extent = image.extent,
		.mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
		.tiling = VK_IMAGE_TILING_OPTIMAL, .usage = usage, .sharingMode = VK_SHARING_MODE_EXCLUSIVE};
	OK (vkCreateImage (dev, &info, NULL, &image.image));
	VkMemoryRequirements requirements;
	vkGetImageMemoryRequirements (dev, image.image, &requirements);
	const VkMemoryAllocateInfo allocation = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
		.allocationSize = requirements.size,
		.memoryTypeIndex = memory_of (requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
	OK (vkAllocateMemory (dev, &allocation, NULL, &image.memory));
	OK (vkBindImageMemory (dev, image.image, image.memory, 0));
	const VkImageViewCreateInfo view = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
		.image = image.image, .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = format,
		.subresourceRange = one_color_level};
	OK (vkCreateImageView (dev, &view, NULL, &image.view));
	VkCommandBuffer command = begin ();
	const VkImageMemoryBarrier ready = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
		.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
		.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
		.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.image = image.image, .subresourceRange = one_color_level};
	vkCmdPipelineBarrier (command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
		0, 0, NULL, 0, NULL, 1, &ready);
	run (command);
	return image;
}

static void sync_commands (VkCommandBuffer command, VkPipelineStageFlags src_stage,
	VkPipelineStageFlags dst_stage, VkAccessFlags src_access, VkAccessFlags dst_access)
{
	const VkMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
		.srcAccessMask = src_access, .dstAccessMask = dst_access};
	vkCmdPipelineBarrier (command, src_stage, dst_stage, 0, 1, &barrier, 0, NULL, 0, NULL);
}

static void upload_image (const test_image_t *image, const void *data, size_t size)
{
	VkDeviceMemory memory;
	VkBuffer staging = buffer_of (size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &memory);
	void *mapped;
	OK (vkMapMemory (dev, memory, 0, size, 0, &mapped));
	memcpy (mapped, data, size);
	vkUnmapMemory (dev, memory);
	VkCommandBuffer command = begin ();
	const VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
		.imageExtent = image->extent};
	sync_commands (command, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
	vkCmdCopyBufferToImage (command, staging, image->image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
	sync_commands (command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
		VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
	run (command);
	vkDestroyBuffer (dev, staging, NULL);
	vkFreeMemory (dev, memory, NULL);
}

static void read_image (const test_image_t *image, void *data, size_t size)
{
	VkDeviceMemory memory;
	VkBuffer staging = buffer_of (size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &memory);
	VkCommandBuffer command = begin ();
	const VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
		.imageExtent = image->extent};
	sync_commands (command, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
		VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
	vkCmdCopyImageToBuffer (command, image->image, VK_IMAGE_LAYOUT_GENERAL, staging, 1, &copy);
	sync_commands (command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
		VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT);
	run (command);
	void *mapped;
	OK (vkMapMemory (dev, memory, 0, size, 0, &mapped));
	memcpy (data, mapped, size);
	vkUnmapMemory (dev, memory);
	vkDestroyBuffer (dev, staging, NULL);
	vkFreeMemory (dev, memory, NULL);
}

static void free_image (test_image_t *image)
{
	vkDestroyImageView (dev, image->view, NULL);
	vkDestroyImage (dev, image->image, NULL);
	vkFreeMemory (dev, image->memory, NULL);
}

static VkSampler sampler_clamp (VkFilter filter)
{
	const VkSamplerCreateInfo info = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
		.magFilter = filter, .minFilter = filter, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
	VkSampler result;
	OK (vkCreateSampler (dev, &info, NULL, &result));
	return result;
}

static VkPipeline test_pipeline_specialized (VkPipelineLayout layout, const char *path, const VkSpecializationInfo *specialization)
{
	VkShaderModule module = shader_of (path);
	const VkComputePipelineCreateInfo info = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
		.stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			.stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = module, .pName = "main", .pSpecializationInfo = specialization},
		.layout = layout};
	VkPipeline pipeline;
	OK (vkCreateComputePipelines (dev, VK_NULL_HANDLE, 1, &info, NULL, &pipeline));
	vkDestroyShaderModule (dev, module, NULL);
	return pipeline;
}

static float read_half (uint16_t bits)
{
	const int exponent = (bits >> 10) & 31, mantissa = bits & 1023;
	const float value = exponent == 31 ? (mantissa ? NAN : INFINITY) :
		exponent ? ldexpf ((float)(mantissa + 1024), exponent - 25) : ldexpf ((float)mantissa, -24);
	return (bits & 0x8000) ? -value : value;
}

#endif
