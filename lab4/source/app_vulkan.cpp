#include "app_vulkan.hpp"
#include "app_shared.hpp"
#include "app_texture.hpp"
#include "graphics_internal.hpp"

#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <glm/gtc/constants.hpp>

namespace application {

namespace {

void generateSphere() {
	sphere_vertices.clear();
	sphere_indices.clear();
	sphere_vertices.reserve(std::size_t(sphere_stacks + 1) * std::size_t(sphere_slices + 1));
	sphere_indices.reserve(std::size_t(sphere_stacks) * std::size_t(sphere_slices) * 6);

	const float pi = glm::pi<float>();
	const float two_pi = glm::two_pi<float>();
	for (int i = 0; i <= sphere_stacks; ++i) {
		const float theta = pi * float(i) / float(sphere_stacks);
		const float sin_theta = std::sin(theta);
		const float cos_theta = std::cos(theta);
		const float v = float(i) / float(sphere_stacks);
		for (int j = 0; j <= sphere_slices; ++j) {
			const float phi = two_pi * float(j) / float(sphere_slices);
			const float sin_phi = std::sin(phi);
			const float cos_phi = std::cos(phi);
			const float u = float(j) / float(sphere_slices);

			const glm::vec3 position(sin_theta * cos_phi, cos_theta, sin_theta * sin_phi);
			const glm::vec3 normal = glm::normalize(position);
			sphere_vertices.push_back({ position, normal, glm::vec2(u, v) });
		}
	}

	const uint32_t row_stride = uint32_t(sphere_slices + 1);
	for (int i = 0; i < sphere_stacks; ++i) {
		for (int j = 0; j < sphere_slices; ++j) {
			const uint32_t a = uint32_t(i) * row_stride + uint32_t(j);
			const uint32_t b = a + row_stride;
			const uint32_t c = a + 1;
			const uint32_t d = b + 1;

			sphere_indices.push_back(a);
			sphere_indices.push_back(b);
			sphere_indices.push_back(c);
			sphere_indices.push_back(c);
			sphere_indices.push_back(b);
			sphere_indices.push_back(d);
		}
	}
}

VkShaderModule loadShaderModule(const std::string& path) {
	std::ifstream file(path, std::ios::binary | std::ios::ate);
	if (!file) {
		std::cerr << "Failed to open shader file: " << path << '\n';
		return VK_NULL_HANDLE;
	}

	const std::streamsize size = file.tellg();
	if (size <= 0) {
		return VK_NULL_HANDLE;
	}

	file.seekg(0, std::ios::beg);
	std::vector<char> buffer(static_cast<std::size_t>(size));
	if (!file.read(buffer.data(), size)) {
		return VK_NULL_HANDLE;
	}

	const VkShaderModuleCreateInfo info = {
		.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
		.codeSize = static_cast<std::size_t>(size),
		.pCode = reinterpret_cast<const uint32_t*>(buffer.data()),
	};

	VkShaderModule module = VK_NULL_HANDLE;
	VkResult result = vkCreateShaderModule(graphics::internal::context.device, &info, nullptr, &module);
	if (result != VK_SUCCESS) {
		return VK_NULL_HANDLE;
	}
	return module;
}

} // namespace

bool createLineBuffer() {
	const VmaAllocator allocator = graphics::internal::context.allocator;
	const VkDeviceSize buffer_size = sizeof(LineVertex) * MAX_SPOT_LIGHTS * 8;

	const VkBufferCreateInfo buffer_info = {
		.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
		.size = buffer_size,
		.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
		.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
	};

	const VmaAllocationCreateInfo alloc_info = {
		.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
		         VMA_ALLOCATION_CREATE_MAPPED_BIT,
		.usage = VMA_MEMORY_USAGE_AUTO,
	};

	VmaAllocationInfo info{};
	if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
	                    &vk_line_buffer, &vma_line_buffer, &info) != VK_SUCCESS) {
		std::cerr << "Failed to create line buffer\n";
		return false;
	}
	vk_line_mapped = info.pMappedData;
	return true;
}

bool createSphereBuffers() {
	generateSphere();
	const VmaAllocator allocator = graphics::internal::context.allocator;

	const VkDeviceSize vsize = sizeof(Vertex) * sphere_vertices.size();
	const VkDeviceSize isize = sizeof(uint32_t) * sphere_indices.size();

	vk_vertex_staging_offset = vk_staging_offset;
	std::memcpy(vk_staging_mapped + vk_staging_offset,
	            sphere_vertices.data(), vsize);
	vk_staging_offset += vsize;
	vk_vertex_size = vsize;

	vk_index_staging_offset = vk_staging_offset;
	std::memcpy(vk_staging_mapped + vk_staging_offset,
	            sphere_indices.data(), isize);
	vk_staging_offset += isize;
	vk_index_size = isize;

	{
		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = vsize,
			.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo alloc_info = { .usage = VMA_MEMORY_USAGE_GPU_ONLY };
		if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
		                    &vk_vertex_buffer, &vma_vertex_buffer, nullptr) != VK_SUCCESS) {
			std::cerr << "Failed to create VRAM vertex buffer\n";
			return false;
		}
	}
	{
		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = isize,
			.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo alloc_info = { .usage = VMA_MEMORY_USAGE_GPU_ONLY };
		if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
		                    &vk_index_buffer, &vma_index_buffer, nullptr) != VK_SUCCESS) {
			std::cerr << "Failed to create VRAM index buffer\n";
			return false;
		}
	}

	const auto& context = graphics::internal::context;
	VkCommandPool cmd_pool = VK_NULL_HANDLE;
	VkCommandBuffer cmd = VK_NULL_HANDLE;
	if (!beginOneShotCommands(context.device, context.graphics_queue_index, cmd_pool, cmd)) {
		return false;
	}

	const VkBufferCopy vertex_copy = {
		.srcOffset = vk_vertex_staging_offset,
		.dstOffset = 0,
		.size = vsize,
	};
	vkCmdCopyBuffer(cmd, vk_staging_buffer, vk_vertex_buffer, 1, &vertex_copy);

	const VkBufferCopy index_copy = {
		.srcOffset = vk_index_staging_offset,
		.dstOffset = 0,
		.size = isize,
	};
	vkCmdCopyBuffer(cmd, vk_staging_buffer, vk_index_buffer, 1, &index_copy);

	submitOneShot(context.device, context.graphics_queue, cmd_pool, cmd);
	return true;
}

bool createFloorBuffers() {
	const VmaAllocator allocator = graphics::internal::context.allocator;

	const float S  = 1.0f;
	const float uv = 5.0f;

	floor_vertices = {
		{ {-S, 0.0f, -S}, {0, 1, 0}, {0,  0 } },
		{ {-S, 0.0f,  S}, {0, 1, 0}, {0,  uv} },
		{ { S, 0.0f,  S}, {0, 1, 0}, {uv, uv} },
		{ { S, 0.0f, -S}, {0, 1, 0}, {uv, 0 } },
	};
	floor_indices = { 0, 1, 2, 0, 2, 3 };

	const VkDeviceSize vsize = sizeof(Vertex) * floor_vertices.size();
	const VkDeviceSize isize = sizeof(uint32_t) * floor_indices.size();

	{
		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = vsize,
			.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo alloc_info = { .usage = VMA_MEMORY_USAGE_GPU_ONLY };
		if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
		                    &vk_floor_vertex_buffer, &vma_floor_vertex_buffer, nullptr) != VK_SUCCESS) {
			std::cerr << "Failed to create floor vertex buffer\n";
			return false;
		}
	}
	{
		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = isize,
			.usage = VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo alloc_info = { .usage = VMA_MEMORY_USAGE_GPU_ONLY };
		if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
		                    &vk_floor_index_buffer, &vma_floor_index_buffer, nullptr) != VK_SUCCESS) {
			std::cerr << "Failed to create floor index buffer\n";
			return false;
		}
	}

	const auto& context = graphics::internal::context;
	VkCommandPool cmd_pool = VK_NULL_HANDLE;
	VkCommandBuffer cmd = VK_NULL_HANDLE;
	if (!beginOneShotCommands(context.device, context.graphics_queue_index, cmd_pool, cmd)) {
		return false;
	}

	const VkDeviceSize floor_v_staging = vk_staging_offset;
	std::memcpy(vk_staging_mapped + vk_staging_offset, floor_vertices.data(), vsize);
	vk_staging_offset += vsize;

	const VkDeviceSize floor_i_staging = vk_staging_offset;
	std::memcpy(vk_staging_mapped + vk_staging_offset, floor_indices.data(), isize);
	vk_staging_offset += isize;

	const VkBufferCopy vcopy = { .srcOffset = floor_v_staging, .dstOffset = 0, .size = vsize };
	vkCmdCopyBuffer(cmd, vk_staging_buffer, vk_floor_vertex_buffer, 1, &vcopy);

	const VkBufferCopy icopy = { .srcOffset = floor_i_staging, .dstOffset = 0, .size = isize };
	vkCmdCopyBuffer(cmd, vk_staging_buffer, vk_floor_index_buffer, 1, &icopy);

	submitOneShot(context.device, context.graphics_queue, cmd_pool, cmd);
	return true;
}

bool createUniformBuffers() {
	const VmaAllocator allocator = graphics::internal::context.allocator;

	{
		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = sizeof(SceneUniforms),
			.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo alloc_info = {
			.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
			         VMA_ALLOCATION_CREATE_MAPPED_BIT,
			.usage = VMA_MEMORY_USAGE_AUTO,
		};
		VmaAllocationInfo info{};
		if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
		                    &vk_scene_uniform_buffer, &vma_scene_uniform_buffer, &info) != VK_SUCCESS) {
			return false;
		}
		vk_scene_uniform_mapped = static_cast<SceneUniforms*>(info.pMappedData);
	}

	const auto& context = graphics::internal::context;

	VkPhysicalDeviceProperties props{};
	vkGetPhysicalDeviceProperties(context.physical_device, &props);
	const VkDeviceSize align = props.limits.minUniformBufferOffsetAlignment;
	vk_model_uniform_sizeof =
		(sizeof(ModelUniform) + align - 1) & ~(align - 1);

	const VkBufferCreateInfo model_ubo_info = {
		.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
		.size = vk_model_uniform_sizeof * MAX_MODELS,
		.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
		.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
	};
	const VmaAllocationCreateInfo model_ubo_alloc = {
		.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
				VMA_ALLOCATION_CREATE_MAPPED_BIT,
		.usage = VMA_MEMORY_USAGE_AUTO,
	};
	VmaAllocationInfo model_ubo_mapped{};
	if (vmaCreateBuffer(allocator, &model_ubo_info, &model_ubo_alloc,
						&vk_model_uniform_buffer, &vma_model_uniform_buffer,
						&model_ubo_mapped) != VK_SUCCESS) {
		std::cerr << "Failed to create dynamic model uniform buffer\n";
		return false;
	}
	vk_model_uniform_mapped = static_cast<uint8_t*>(model_ubo_mapped.pMappedData);

	{
		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = sizeof(PointLight) * MAX_POINT_LIGHTS,
			.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo alloc_info = {
			.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
			         VMA_ALLOCATION_CREATE_MAPPED_BIT,
			.usage = VMA_MEMORY_USAGE_AUTO,
		};
		VmaAllocationInfo info{};
		if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
		                    &vk_point_light_buffer, &vma_point_light_buffer, &info) != VK_SUCCESS) {
			return false;
		}
		vk_point_light_mapped = info.pMappedData;
	}

	{
		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = sizeof(SpotLight) * MAX_SPOT_LIGHTS,
			.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo alloc_info = {
			.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
			         VMA_ALLOCATION_CREATE_MAPPED_BIT,
			.usage = VMA_MEMORY_USAGE_AUTO,
		};
		VmaAllocationInfo info{};
		if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
		                    &vk_spot_light_buffer, &vma_spot_light_buffer, &info) != VK_SUCCESS) {
			return false;
		}
		vk_spot_light_mapped = info.pMappedData;
	}

		{
		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = sizeof(ShadowUniforms),
			.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo alloc_info = {
			.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
			         VMA_ALLOCATION_CREATE_MAPPED_BIT,
			.usage = VMA_MEMORY_USAGE_AUTO,
		};
		VmaAllocationInfo info{};
		if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
		                    &vk_shadow_uniform_buffer, &vma_shadow_uniform_buffer, &info) != VK_SUCCESS) {
			std::cerr << "Failed to create shadow uniform buffer\n";
			return false;
		}
		vk_shadow_uniform_mapped = static_cast<ShadowUniforms*>(info.pMappedData);
	}

	{
		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = sizeof(ShadowUniforms),
			.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo alloc_info = {
			.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
			         VMA_ALLOCATION_CREATE_MAPPED_BIT,
			.usage = VMA_MEMORY_USAGE_AUTO,
		};
		VmaAllocationInfo info{};
		if (vmaCreateBuffer(allocator, &buffer_info, &alloc_info,
		                    &vk_spot_shadow_uniform_buffer, &vma_spot_shadow_uniform_buffer, &info) != VK_SUCCESS) {
			std::cerr << "Failed to create spot shadow uniform buffer\n";
			return false;
		}
		vk_spot_shadow_uniform_mapped = static_cast<ShadowUniforms*>(info.pMappedData);
	}

	return true;
}

bool createShadowMap() {
	const auto& context = graphics::internal::context;

	const VkFormat candidates[] = {
		VK_FORMAT_D32_SFLOAT,
		VK_FORMAT_D32_SFLOAT_S8_UINT,
		VK_FORMAT_D24_UNORM_S8_UINT,
	};
	shadow_image_format = VK_FORMAT_UNDEFINED;
	for (VkFormat f : candidates) {
		VkFormatProperties props{};
		vkGetPhysicalDeviceFormatProperties(context.physical_device, f, &props);
		if (props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
			shadow_image_format = f;
			break;
		}
	}
	if (shadow_image_format == VK_FORMAT_UNDEFINED) {
		std::cerr << "No supported depth format for shadow map\n";
		return false;
	}

	const VkImageCreateInfo image_info = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
		.imageType = VK_IMAGE_TYPE_2D,
		.format = shadow_image_format,
		.extent = { shadow_map_size, shadow_map_size, 1 },
		.mipLevels = 1,
		.arrayLayers = 1,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.tiling = VK_IMAGE_TILING_OPTIMAL,
		.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
		       | VK_IMAGE_USAGE_SAMPLED_BIT,
		.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
	};
	const VmaAllocationCreateInfo alloc_info = { .usage = VMA_MEMORY_USAGE_GPU_ONLY };
	if (vmaCreateImage(context.allocator, &image_info, &alloc_info,
	                   &shadow_image, &shadow_image_allocation, nullptr) != VK_SUCCESS) {
		std::cerr << "Failed to create shadow map image\n";
		return false;
	}

	const VkImageViewCreateInfo view_info = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
		.image = shadow_image,
		.viewType = VK_IMAGE_VIEW_TYPE_2D,
		.format = shadow_image_format,
		.subresourceRange = {
			.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
			.baseMipLevel = 0, .levelCount = 1,
			.baseArrayLayer = 0, .layerCount = 1,
		},
	};
	if (vkCreateImageView(context.device, &view_info, nullptr, &shadow_image_view) != VK_SUCCESS) {
		std::cerr << "Failed to create shadow map view\n";
		return false;
	}

	const VkSamplerCreateInfo sampler_info = {
		.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
		.magFilter = VK_FILTER_LINEAR,
		.minFilter = VK_FILTER_LINEAR,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
		.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
		.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
		.anisotropyEnable = VK_FALSE,
		.maxAnisotropy = 1.0f,
		.compareEnable = VK_TRUE,
		.compareOp = VK_COMPARE_OP_LESS,
		.minLod = 0.0f,
		.maxLod = 0.0f,
		.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE,
		.unnormalizedCoordinates = VK_FALSE,
	};
	if (vkCreateSampler(context.device, &sampler_info, nullptr, &shadow_sampler) != VK_SUCCESS) {
		std::cerr << "Failed to create shadow sampler\n";
		return false;
	}

	return true;
}

bool createSpotShadowMap() {
	const auto& context = graphics::internal::context;

	const VkImageCreateInfo image_info = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
		.imageType = VK_IMAGE_TYPE_2D,
		.format = shadow_image_format,
		.extent = { spot_shadow_map_size, spot_shadow_map_size, 1 },
		.mipLevels = 1,
		.arrayLayers = 1,
		.samples = VK_SAMPLE_COUNT_1_BIT,
		.tiling = VK_IMAGE_TILING_OPTIMAL,
		.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
		       | VK_IMAGE_USAGE_SAMPLED_BIT,
		.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
	};
	const VmaAllocationCreateInfo alloc_info = { .usage = VMA_MEMORY_USAGE_GPU_ONLY };
	if (vmaCreateImage(context.allocator, &image_info, &alloc_info,
	                   &spot_shadow_image, &spot_shadow_image_allocation, nullptr) != VK_SUCCESS) {
		std::cerr << "Failed to create spot shadow image\n";
		return false;
	}

	const VkImageViewCreateInfo view_info = {
		.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
		.image = spot_shadow_image,
		.viewType = VK_IMAGE_VIEW_TYPE_2D,
		.format = shadow_image_format,
		.subresourceRange = {
			.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
			.baseMipLevel = 0, .levelCount = 1,
			.baseArrayLayer = 0, .layerCount = 1,
		},
	};
	if (vkCreateImageView(context.device, &view_info, nullptr, &spot_shadow_image_view) != VK_SUCCESS) {
		std::cerr << "Failed to create spot shadow image view\n";
		return false;
	}

	return true;
}

bool createDescriptorSetLayouts() {
	{
		const VkDescriptorSetLayoutBinding bindings[] = {
			{
				.binding = 0,
				.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
			},
			{
				.binding = 1,
				.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
			},
			{
				.binding = 2,
				.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
			},
			{
				.binding = 3,
				.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
			},
		};
		const VkDescriptorSetLayoutCreateInfo info = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
			.bindingCount = 4,
			.pBindings = bindings,
		};
		VkResult result = vkCreateDescriptorSetLayout(
			graphics::internal::context.device, &info, nullptr, &vk_model_descriptor_set_layout);
		if (result != VK_SUCCESS) return false;
	}

	{
		const VkDescriptorSetLayoutBinding bindings[] = {
			{
				.binding = 0,
				.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
			},
			{
				.binding = 1,
				.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
			},
			{
				.binding = 2,
				.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
			},
			{
				.binding = 3,
				.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
			},
			{
				.binding = 4,
				.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
			},
		};
		const VkDescriptorSetLayoutCreateInfo info = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
			.bindingCount = 5,
			.pBindings = bindings,
		};
		VkResult result = vkCreateDescriptorSetLayout(
			graphics::internal::context.device, &info, nullptr, &vk_scene_descriptor_set_layout);
		if (result != VK_SUCCESS) return false;
	}

	{
		const VkDescriptorSetLayoutBinding bindings[] = {
			{
				.binding = 0,
				.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
				.descriptorCount = 1,
				.stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
			},
		};
		const VkDescriptorSetLayoutCreateInfo info = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
			.bindingCount = 1,
			.pBindings = bindings,
		};
		if (vkCreateDescriptorSetLayout(
				graphics::internal::context.device, &info, nullptr,
				&vk_shadow_descriptor_set_layout) != VK_SUCCESS) {
			return false;
		}
	}

	return true;
}

bool createDescriptorPool() {
	const VkDescriptorPoolSize pool_sizes[] = {
		{
			.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 3,
		},
		{
			.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
			.descriptorCount = MAX_MATERIALS,
		},
		{
			.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
			.descriptorCount = 2,
		},
		{
			.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
			.descriptorCount = 3 * MAX_MATERIALS + 2,
		},
	};
	const VkDescriptorPoolCreateInfo pool_info = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
		.maxSets = 1 + MAX_MATERIALS + 2,
		.poolSizeCount = 4,
		.pPoolSizes = pool_sizes,
	};
	VkResult result = vkCreateDescriptorPool(
		graphics::internal::context.device, &pool_info, nullptr, &vk_descriptor_pool);
	return result == VK_SUCCESS;
}

bool allocateDescriptorSets() {
	const VkDescriptorSetAllocateInfo scene_alloc = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool = vk_descriptor_pool,
		.descriptorSetCount = 1,
		.pSetLayouts = &vk_scene_descriptor_set_layout,
	};
	VkResult result = vkAllocateDescriptorSets(
		graphics::internal::context.device, &scene_alloc, &vk_scene_descriptor_set);
	if (result != VK_SUCCESS) {
		return false;
	}

	VkDescriptorSetLayout material_layouts[MAX_MATERIALS];
	for (uint32_t m = 0; m < MAX_MATERIALS; ++m) {
		material_layouts[m] = vk_model_descriptor_set_layout;
	}
	
	const VkDescriptorSetAllocateInfo model_alloc = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool = vk_descriptor_pool,
		.descriptorSetCount = MAX_MATERIALS,
		.pSetLayouts = material_layouts,
	};
	result = vkAllocateDescriptorSets(
		graphics::internal::context.device, &model_alloc, vk_material_descriptor_sets);
	if (result != VK_SUCCESS) {
		return false;
	}

	const VkDescriptorSetAllocateInfo shadow_alloc = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool = vk_descriptor_pool,
		.descriptorSetCount = 1,
		.pSetLayouts = &vk_shadow_descriptor_set_layout,
	};
	result = vkAllocateDescriptorSets(
		graphics::internal::context.device, &shadow_alloc, &vk_shadow_descriptor_set);
	if (result != VK_SUCCESS) {
		return false;
	}

	const VkDescriptorSetAllocateInfo spot_shadow_alloc = {
		.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
		.descriptorPool = vk_descriptor_pool,
		.descriptorSetCount = 1,
		.pSetLayouts = &vk_shadow_descriptor_set_layout,
	};
	result = vkAllocateDescriptorSets(
		graphics::internal::context.device, &spot_shadow_alloc, &vk_spot_shadow_descriptor_set);
	return result == VK_SUCCESS;
}

void writeDescriptorSets() {
	const VkDescriptorBufferInfo scene_ubo = {
		.buffer = vk_scene_uniform_buffer,
		.offset = 0,
		.range = sizeof(SceneUniforms),
	};
	const VkDescriptorBufferInfo point_buf = {
		.buffer = vk_point_light_buffer,
		.offset = 0,
		.range = VK_WHOLE_SIZE,
	};
	const VkDescriptorBufferInfo spot_buf = {
		.buffer = vk_spot_light_buffer,
		.offset = 0,
		.range = VK_WHOLE_SIZE,
	};
	const VkDescriptorImageInfo shadow_image_info = {
		.sampler = shadow_sampler,
		.imageView = shadow_image_view,
		.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
	};
	const VkDescriptorImageInfo spot_shadow_image_info = {
		.sampler = shadow_sampler,
		.imageView = spot_shadow_image_view,
		.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
	};

	VkWriteDescriptorSet scene_writes[5] = {
		{
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = vk_scene_descriptor_set,
			.dstBinding = 0,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.pBufferInfo = &scene_ubo,
		},
		{
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = vk_scene_descriptor_set,
			.dstBinding = 1,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
			.pBufferInfo = &point_buf,
		},
		{
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = vk_scene_descriptor_set,
			.dstBinding = 2,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
			.pBufferInfo = &spot_buf,
		},
		{
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = vk_scene_descriptor_set,
			.dstBinding = 3,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
			.pImageInfo = &shadow_image_info,
		},
		{
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = vk_scene_descriptor_set,
			.dstBinding = 4,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
			.pImageInfo = &spot_shadow_image_info,
		},
	};
	vkUpdateDescriptorSets(graphics::internal::context.device, 5, scene_writes, 0, nullptr);

	for (uint32_t m = 0; m < MAX_MATERIALS; ++m) {
		const VkDescriptorBufferInfo model_ubo = {
			.buffer = vk_model_uniform_buffer,
			.offset = 0,
			.range = sizeof(ModelUniform),
		};

		const uint32_t num_textures = static_cast<uint32_t>(g_textures.size());

		const int albedo_idx = (m / 1) % num_textures;
		const int specular_idx = (m / num_textures) % num_textures;
		const int emissive_idx = (m / (num_textures * num_textures)) % num_textures;

		const Texture& tex_a = g_textures[albedo_idx];
		const Texture& tex_s = g_textures[specular_idx];
		const Texture& tex_e = g_textures[emissive_idx];

		const VkDescriptorImageInfo image_infos[] = {
			{
				.sampler = tex_a.sampler,
				.imageView = tex_a.view,
				.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			},
			{
				.sampler = tex_s.sampler,
				.imageView = tex_s.view,
				.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			},
			{
				.sampler = tex_e.sampler,
				.imageView = tex_e.view,
				.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			},
		};

		const VkWriteDescriptorSet writes[] = {
			{
				.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
				.dstSet = vk_material_descriptor_sets[m],
				.dstBinding = 0,
				.descriptorCount = 1,
				.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
				.pBufferInfo = &model_ubo,
			},
			{
				.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
				.dstSet = vk_material_descriptor_sets[m],
				.dstBinding = 1,
				.descriptorCount = 1,
				.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				.pImageInfo = &image_infos[0],
			},
			{
				.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
				.dstSet = vk_material_descriptor_sets[m],
				.dstBinding = 2,
				.descriptorCount = 1,
				.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				.pImageInfo = &image_infos[1],
			},
			{
				.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
				.dstSet = vk_material_descriptor_sets[m],
				.dstBinding = 3,
				.descriptorCount = 1,
				.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				.pImageInfo = &image_infos[2],
			},
		};
		vkUpdateDescriptorSets(graphics::internal::context.device, 4, writes, 0, nullptr);
	};
		const VkDescriptorBufferInfo shadow_ubo = {
		.buffer = vk_shadow_uniform_buffer,
		.offset = 0,
		.range = sizeof(ShadowUniforms),
	};
	const VkWriteDescriptorSet shadow_write = {
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.dstSet = vk_shadow_descriptor_set,
		.dstBinding = 0,
		.descriptorCount = 1,
		.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
		.pBufferInfo = &shadow_ubo,
	};
	vkUpdateDescriptorSets(graphics::internal::context.device, 1, &shadow_write, 0, nullptr);

	const VkDescriptorBufferInfo spot_shadow_ubo = {
		.buffer = vk_spot_shadow_uniform_buffer,
		.offset = 0,
		.range = sizeof(ShadowUniforms),
	};
	const VkWriteDescriptorSet spot_shadow_write = {
		.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
		.dstSet = vk_spot_shadow_descriptor_set,
		.dstBinding = 0,
		.descriptorCount = 1,
		.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
		.pBufferInfo = &spot_shadow_ubo,
	};
	vkUpdateDescriptorSets(graphics::internal::context.device, 1, &spot_shadow_write, 0, nullptr);
}

bool createPipelineLayout() {
	const VkDescriptorSetLayout set_layouts[] = {
		vk_scene_descriptor_set_layout,
		vk_model_descriptor_set_layout,
	};
	const VkPushConstantRange push_constant = {
		.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
		.offset = 0,
		.size = sizeof(PushData),
	};
	const VkPipelineLayoutCreateInfo info = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
		.setLayoutCount = 2,
		.pSetLayouts = set_layouts,
		.pushConstantRangeCount = 1,
		.pPushConstantRanges = &push_constant,
	};
	VkResult result = vkCreatePipelineLayout(
		graphics::internal::context.device, &info, nullptr, &vk_pipeline_layout);
	return result == VK_SUCCESS;
}

bool createGraphicsPipeline() {
	const VkShaderModule vert_module = loadShaderModule(std::string(SHADER_DIR) + "sphere.vert.spv");
	const VkShaderModule frag_module = loadShaderModule(std::string(SHADER_DIR) + "sphere.frag.spv");
	if (vert_module == VK_NULL_HANDLE || frag_module == VK_NULL_HANDLE) {
		return false;
	}

	const VkPipelineShaderStageCreateInfo stages[] = {
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			.stage = VK_SHADER_STAGE_VERTEX_BIT,
			.module = vert_module,
			.pName = "main",
		},
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			.stage = VK_SHADER_STAGE_FRAGMENT_BIT,
			.module = frag_module,
			.pName = "main",
		},
	};

	const VkVertexInputBindingDescription vertex_binding = {
		.binding = 0,
		.stride = sizeof(Vertex),
		.inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
	};
	const VkVertexInputAttributeDescription vertex_attributes[] = {
		{
			.location = 0,
			.binding = 0,
			.format = VK_FORMAT_R32G32B32_SFLOAT,
			.offset = offsetof(Vertex, position),
		},
		{
			.location = 1,
			.binding = 0,
			.format = VK_FORMAT_R32G32B32_SFLOAT,
			.offset = offsetof(Vertex, normal),
		},
		{
			.location = 2,
			.binding = 0,
			.format = VK_FORMAT_R32G32_SFLOAT,
			.offset = offsetof(Vertex, uv),
		},
	};
	const VkPipelineVertexInputStateCreateInfo vertex_input = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
		.vertexBindingDescriptionCount = 1,
		.pVertexBindingDescriptions = &vertex_binding,
		.vertexAttributeDescriptionCount = 3,
		.pVertexAttributeDescriptions = vertex_attributes,
	};

	const VkPipelineInputAssemblyStateCreateInfo input_assembly = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
		.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
	};
	const VkPipelineViewportStateCreateInfo viewport_state = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
		.viewportCount = 1,
		.scissorCount = 1,
	};
	const VkPipelineRasterizationStateCreateInfo rasterization = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
		.polygonMode = VK_POLYGON_MODE_FILL,
		.cullMode = VK_CULL_MODE_NONE,
		.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
		.lineWidth = 1.0f,
	};
	const VkPipelineMultisampleStateCreateInfo multisample = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
		.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
	};
	const VkPipelineDepthStencilStateCreateInfo depth_stencil = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
		.depthTestEnable = VK_TRUE,
		.depthWriteEnable = VK_TRUE,
		.depthCompareOp = VK_COMPARE_OP_LESS,
	};
	const VkPipelineColorBlendAttachmentState color_attachment = {
		.colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
		                  VK_COLOR_COMPONENT_G_BIT |
		                  VK_COLOR_COMPONENT_B_BIT |
		                  VK_COLOR_COMPONENT_A_BIT,
	};
	const VkPipelineColorBlendStateCreateInfo color_blend = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
		.attachmentCount = 1,
		.pAttachments = &color_attachment,
	};
	const VkDynamicState dynamic_states[] = {
		VK_DYNAMIC_STATE_VIEWPORT,
		VK_DYNAMIC_STATE_SCISSOR,
	};
	const VkPipelineDynamicStateCreateInfo dynamic_state = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
		.dynamicStateCount = 2,
		.pDynamicStates = dynamic_states,
	};

	const VkGraphicsPipelineCreateInfo pipeline_info = {
		.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
		.stageCount = 2,
		.pStages = stages,
		.pVertexInputState = &vertex_input,
		.pInputAssemblyState = &input_assembly,
		.pViewportState = &viewport_state,
		.pRasterizationState = &rasterization,
		.pMultisampleState = &multisample,
		.pDepthStencilState = &depth_stencil,
		.pColorBlendState = &color_blend,
		.pDynamicState = &dynamic_state,
		.layout = vk_pipeline_layout,
		.renderPass = graphics::internal::context.render_pass,
		.subpass = 0,
	};

	VkResult result = vkCreateGraphicsPipelines(
		graphics::internal::context.device, VK_NULL_HANDLE, 1, &pipeline_info, nullptr, &vk_pipeline);
	vkDestroyShaderModule(graphics::internal::context.device, frag_module, nullptr);
	vkDestroyShaderModule(graphics::internal::context.device, vert_module, nullptr);
	return result == VK_SUCCESS;
}

bool createMarkerPipelines() {
	const VkShaderModule vert_module = loadShaderModule(std::string(SHADER_DIR) + "marker.vert.spv");
	const VkShaderModule frag_module = loadShaderModule(std::string(SHADER_DIR) + "marker.frag.spv");
	if (vert_module == VK_NULL_HANDLE || frag_module == VK_NULL_HANDLE) {
		return false;
	}

	const VkPipelineShaderStageCreateInfo stages[] = {
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			.stage = VK_SHADER_STAGE_VERTEX_BIT,
			.module = vert_module,
			.pName = "main",
		},
		{
			.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			.stage = VK_SHADER_STAGE_FRAGMENT_BIT,
			.module = frag_module,
			.pName = "main",
		},
	};

	const VkPipelineViewportStateCreateInfo viewport_state = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
		.viewportCount = 1,
		.scissorCount = 1,
	};
	const VkPipelineRasterizationStateCreateInfo rasterization = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
		.polygonMode = VK_POLYGON_MODE_FILL,
		.cullMode = VK_CULL_MODE_NONE,
		.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
		.lineWidth = 1.0f,
	};
	const VkPipelineMultisampleStateCreateInfo multisample = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
		.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
	};
	const VkPipelineDepthStencilStateCreateInfo depth_stencil = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
		.depthTestEnable = VK_TRUE,
		.depthWriteEnable = VK_TRUE,
		.depthCompareOp = VK_COMPARE_OP_LESS,
	};
	const VkPipelineColorBlendAttachmentState color_attachment = {
		.colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
		                  VK_COLOR_COMPONENT_G_BIT |
		                  VK_COLOR_COMPONENT_B_BIT |
		                  VK_COLOR_COMPONENT_A_BIT,
	};
	const VkPipelineColorBlendStateCreateInfo color_blend = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
		.attachmentCount = 1,
		.pAttachments = &color_attachment,
	};
	const VkDynamicState dynamic_states[] = {
		VK_DYNAMIC_STATE_VIEWPORT,
		VK_DYNAMIC_STATE_SCISSOR,
	};
	const VkPipelineDynamicStateCreateInfo dynamic_state = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
		.dynamicStateCount = 2,
		.pDynamicStates = dynamic_states,
	};

	{
		const VkVertexInputBindingDescription binding = {
			.binding = 0,
			.stride = sizeof(Vertex),
			.inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
		};
		const VkVertexInputAttributeDescription attrs[] = {
			{
				.location = 0,
				.binding = 0,
				.format = VK_FORMAT_R32G32B32_SFLOAT,
				.offset = offsetof(Vertex, position),
			},
			{
				.location = 1,
				.binding = 0,
				.format = VK_FORMAT_R32G32B32_SFLOAT,
				.offset = offsetof(Vertex, normal),
			},
			{
				.location = 2,
				.binding = 0,
				.format = VK_FORMAT_R32G32_SFLOAT,
				.offset = offsetof(Vertex, uv),
			},
		};
		const VkPipelineVertexInputStateCreateInfo vertex_input = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
			.vertexBindingDescriptionCount = 1,
			.pVertexBindingDescriptions = &binding,
			.vertexAttributeDescriptionCount = 3,
			.pVertexAttributeDescriptions = attrs,
		};
		const VkPipelineInputAssemblyStateCreateInfo input_assembly = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
			.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
		};

		const VkGraphicsPipelineCreateInfo info = {
			.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
			.stageCount = 2,
			.pStages = stages,
			.pVertexInputState = &vertex_input,
			.pInputAssemblyState = &input_assembly,
			.pViewportState = &viewport_state,
			.pRasterizationState = &rasterization,
			.pMultisampleState = &multisample,
			.pDepthStencilState = &depth_stencil,
			.pColorBlendState = &color_blend,
			.pDynamicState = &dynamic_state,
			.layout = vk_pipeline_layout,
			.renderPass = graphics::internal::context.render_pass,
			.subpass = 0,
		};
		vkCreateGraphicsPipelines(
			graphics::internal::context.device, VK_NULL_HANDLE, 1, &info, nullptr, &vk_marker_sphere_pipeline);
	}

	{
		const VkVertexInputBindingDescription binding = {
			.binding = 0,
			.stride = sizeof(LineVertex),
			.inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
		};
		const VkVertexInputAttributeDescription attrs[] = {
			{
				.location = 0,
				.binding = 0,
				.format = VK_FORMAT_R32G32B32_SFLOAT,
				.offset = 0,
			},
		};
		const VkPipelineVertexInputStateCreateInfo vertex_input = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
			.vertexBindingDescriptionCount = 1,
			.pVertexBindingDescriptions = &binding,
			.vertexAttributeDescriptionCount = 1,
			.pVertexAttributeDescriptions = attrs,
		};
		const VkPipelineInputAssemblyStateCreateInfo input_assembly = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
			.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
		};

		const VkGraphicsPipelineCreateInfo info = {
			.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
			.stageCount = 2,
			.pStages = stages,
			.pVertexInputState = &vertex_input,
			.pInputAssemblyState = &input_assembly,
			.pViewportState = &viewport_state,
			.pRasterizationState = &rasterization,
			.pMultisampleState = &multisample,
			.pDepthStencilState = &depth_stencil,
			.pColorBlendState = &color_blend,
			.pDynamicState = &dynamic_state,
			.layout = vk_pipeline_layout,
			.renderPass = graphics::internal::context.render_pass,
			.subpass = 0,
		};
		vkCreateGraphicsPipelines(
			graphics::internal::context.device, VK_NULL_HANDLE, 1, &info, nullptr, &vk_marker_line_pipeline);
	}

	vkDestroyShaderModule(graphics::internal::context.device, frag_module, nullptr);
	vkDestroyShaderModule(graphics::internal::context.device, vert_module, nullptr);
	return true;
}

bool createShadowPipeline() {
	const auto& context = graphics::internal::context;

	{
		const VkDescriptorSetLayout set_layouts[] = {
			vk_shadow_descriptor_set_layout,
			vk_model_descriptor_set_layout,
		};
		const VkPipelineLayoutCreateInfo info = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
			.setLayoutCount = 2,
			.pSetLayouts = set_layouts,
		};
		if (vkCreatePipelineLayout(context.device, &info, nullptr,
		                           &vk_shadow_pipeline_layout) != VK_SUCCESS) {
			std::cerr << "Failed to create shadow pipeline layout\n";
			return false;
		}
	}

	const VkShaderModule vert = loadShaderModule(std::string(SHADER_DIR) + "shadowmapping.vert.spv");
	if (vert == VK_NULL_HANDLE) {
		std::cerr << "Failed to load shadowmapping.vert.spv\n";
		return false;
	}

	const VkPipelineShaderStageCreateInfo stage = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
		.stage = VK_SHADER_STAGE_VERTEX_BIT,
		.module = vert,
		.pName = "main",
	};

	const VkVertexInputBindingDescription binding = {
		.binding = 0,
		.stride = sizeof(Vertex),
		.inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
	};
	const VkVertexInputAttributeDescription attribute = {
		.location = 0,
		.binding = 0,
		.format = VK_FORMAT_R32G32B32_SFLOAT,
		.offset = offsetof(Vertex, position),
	};
	const VkPipelineVertexInputStateCreateInfo vertex_input = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
		.vertexBindingDescriptionCount = 1,
		.pVertexBindingDescriptions = &binding,
		.vertexAttributeDescriptionCount = 1,
		.pVertexAttributeDescriptions = &attribute,
	};

	const VkPipelineInputAssemblyStateCreateInfo input_assembly = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
		.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
	};

	const VkPipelineViewportStateCreateInfo viewport_state = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
		.viewportCount = 1,
		.scissorCount = 1,
	};

	const VkPipelineRasterizationStateCreateInfo raster = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
		.polygonMode = VK_POLYGON_MODE_FILL,
		.cullMode = VK_CULL_MODE_FRONT_BIT,
		.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
		.depthBiasEnable = VK_TRUE,
		.lineWidth = 1.0f,
	};

	const VkPipelineMultisampleStateCreateInfo multisample = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
		.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
	};

	const VkPipelineDepthStencilStateCreateInfo depth_stencil = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
		.depthTestEnable = VK_TRUE,
		.depthWriteEnable = VK_TRUE,
		.depthCompareOp = VK_COMPARE_OP_LESS,
	};

	const VkPipelineColorBlendStateCreateInfo color_blend = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
		.attachmentCount = 0,
	};

	const VkDynamicState dyn_states[] = {
		VK_DYNAMIC_STATE_VIEWPORT,
		VK_DYNAMIC_STATE_SCISSOR,
		VK_DYNAMIC_STATE_DEPTH_BIAS,
	};
	const VkPipelineDynamicStateCreateInfo dyn_state = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
		.dynamicStateCount = 3,
		.pDynamicStates = dyn_states,
	};

	const VkPipelineRenderingCreateInfo rendering_info = {
		.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
		.colorAttachmentCount = 0,
		.pColorAttachmentFormats = nullptr,
		.depthAttachmentFormat = shadow_image_format,
		.stencilAttachmentFormat = VK_FORMAT_UNDEFINED,
	};

	const VkGraphicsPipelineCreateInfo info = {
		.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
		.pNext = &rendering_info,
		.stageCount = 1,
		.pStages = &stage,
		.pVertexInputState = &vertex_input,
		.pInputAssemblyState = &input_assembly,
		.pViewportState = &viewport_state,
		.pRasterizationState = &raster,
		.pMultisampleState = &multisample,
		.pDepthStencilState = &depth_stencil,
		.pColorBlendState = &color_blend,
		.pDynamicState = &dyn_state,
		.layout = vk_shadow_pipeline_layout,
		.renderPass = VK_NULL_HANDLE,
		.subpass = 0,
	};

	const VkResult result = vkCreateGraphicsPipelines(
		context.device, VK_NULL_HANDLE, 1, &info, nullptr, &vk_shadow_pipeline);
	vkDestroyShaderModule(context.device, vert, nullptr);
	if (result != VK_SUCCESS) {
		std::cerr << "Failed to create shadow graphics pipeline\n";
		return false;
	}
	return true;
}

void destroyVulkanResources() {
	auto& context = graphics::internal::context;

	vkQueueWaitIdle(context.graphics_queue);

	destroyTextures();

	if (vk_pipeline != VK_NULL_HANDLE) {
		vkDestroyPipeline(context.device, vk_pipeline, nullptr);
	}
	if (vk_marker_sphere_pipeline != VK_NULL_HANDLE) {
		vkDestroyPipeline(context.device, vk_marker_sphere_pipeline, nullptr);
	}
	if (vk_marker_line_pipeline != VK_NULL_HANDLE) {
		vkDestroyPipeline(context.device, vk_marker_line_pipeline, nullptr);
	}
	if (vk_shadow_pipeline != VK_NULL_HANDLE) {
		vkDestroyPipeline(context.device, vk_shadow_pipeline, nullptr);
	}
	if (vk_pipeline_layout != VK_NULL_HANDLE) {
		vkDestroyPipelineLayout(context.device, vk_pipeline_layout, nullptr);
	}
	if (vk_shadow_pipeline_layout != VK_NULL_HANDLE) {
		vkDestroyPipelineLayout(context.device, vk_shadow_pipeline_layout, nullptr);
	}
	if (vk_spot_shadow_uniform_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_spot_shadow_uniform_buffer, vma_spot_shadow_uniform_buffer);
	}
	if (spot_shadow_image_view != VK_NULL_HANDLE) {
		vkDestroyImageView(context.device, spot_shadow_image_view, nullptr);
	}
	if (spot_shadow_image != VK_NULL_HANDLE) {
		vmaDestroyImage(context.allocator, spot_shadow_image, spot_shadow_image_allocation);
	}
	if (vk_scene_descriptor_set_layout != VK_NULL_HANDLE) {
		vkDestroyDescriptorSetLayout(context.device, vk_scene_descriptor_set_layout, nullptr);
	}
	if (vk_model_descriptor_set_layout != VK_NULL_HANDLE) {
		vkDestroyDescriptorSetLayout(context.device, vk_model_descriptor_set_layout, nullptr);
	}
	if (vk_descriptor_pool != VK_NULL_HANDLE) {
		vkDestroyDescriptorPool(context.device, vk_descriptor_pool, nullptr);
	}
	if (vk_scene_uniform_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_scene_uniform_buffer, vma_scene_uniform_buffer);
	}
	if (vk_model_uniform_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_model_uniform_buffer, vma_model_uniform_buffer);
	}
	if (vk_point_light_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_point_light_buffer, vma_point_light_buffer);
	}
	if (vk_spot_light_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_spot_light_buffer, vma_spot_light_buffer);
	}
	if (vk_shadow_descriptor_set_layout != VK_NULL_HANDLE) {
		vkDestroyDescriptorSetLayout(context.device, vk_shadow_descriptor_set_layout, nullptr);
	}
	if (vk_shadow_uniform_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_shadow_uniform_buffer, vma_shadow_uniform_buffer);
	}
	if (vk_vertex_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_vertex_buffer, vma_vertex_buffer);
	}
	if (vk_index_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_index_buffer, vma_index_buffer);
	}
	if (vk_floor_vertex_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_floor_vertex_buffer, vma_floor_vertex_buffer);
	}
	if (vk_floor_index_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_floor_index_buffer, vma_floor_index_buffer);
	}
	if (shadow_sampler != VK_NULL_HANDLE) {
		vkDestroySampler(context.device, shadow_sampler, nullptr);
	}
	if (shadow_image_view != VK_NULL_HANDLE) {
		vkDestroyImageView(context.device, shadow_image_view, nullptr);
	}
	if (shadow_image != VK_NULL_HANDLE) {
		vmaDestroyImage(context.allocator, shadow_image, shadow_image_allocation);
	}
	if (vk_line_buffer != VK_NULL_HANDLE) {
		vmaDestroyBuffer(context.allocator, vk_line_buffer, vma_line_buffer);
	}
}

} // namespace application