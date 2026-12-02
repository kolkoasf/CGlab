#include "application.hpp"
#include "app_shared.hpp"
#include "app_vulkan.hpp"
#include "app_texture.hpp"
#include "app_ui.hpp"

#include <cmath>
#include <cstring>
#include <iostream>

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace application {

bool initialize() {
	if (!createStagingBuffer()) return false;
	if (!createSphereBuffers()) return false;
	if (!createLineBuffer()) return false;
	if (!createShadowMap()) return false;
	if (!createFloorBuffers()) return false;
	if (!createSpotShadowMap()) return false;

	Texture tex_albedo, tex_black, tex_specular, tex_emissive;

	if (!loadTextureFromFile(std::string(TEXTURE_DIR) + "texture.png", tex_albedo)) {
		std::cerr << "Failed to load texture.png, using red fallback.\n";
		createSolidColorTexture(255, 0, 0, 255, tex_albedo);
	}
	g_textures.push_back(tex_albedo);

	if (!createSolidColorTexture(0, 0, 0, 255, tex_black)) return false;
	g_textures.push_back(tex_black);

	if (!loadTextureFromFile(std::string(TEXTURE_DIR) + "specular-texture.png", tex_specular)) {
		std::cerr << "Failed to load specular-texture.png, using black fallback.\n";
		createSolidColorTexture(0, 0, 0, 255, tex_specular);
	}
	g_textures.push_back(tex_specular);

	if (!loadTextureFromFile(std::string(TEXTURE_DIR) + "perline-noise.png", tex_emissive)) {
		std::cerr << "Failed to load perline-noise.png, using black fallback.\n";
		createSolidColorTexture(0, 0, 0, 255, tex_emissive);
	}
	g_textures.push_back(tex_emissive);

	if (!flushTextureUploads()) return false;
	if (!createUniformBuffers()) return false;
	if (!createDescriptorSetLayouts()) return false;
	if (!createDescriptorPool()) return false;
	if (!allocateDescriptorSets()) return false;

	writeDescriptorSets();

	if (!createPipelineLayout()) return false;
	if (!createGraphicsPipeline()) return false;
	if (!createMarkerPipelines()) return false;
	if (!createShadowPipeline()) return false;

	return true;
}

void shutdown() {
	destroyVulkanResources();
}

void update([[maybe_unused]] double time) {
	ui_current_time = static_cast<float>(time);
	const auto& context = graphics::internal::context;

	const uint32_t width = context.swapchain_extent.width;
	const uint32_t height = context.swapchain_extent.height;
	const float aspect = (height > 0) ? float(width) / float(height) : 1.0f;

	glm::vec3 front;
	front.x = std::cos(glm::radians(ui_camera_yaw)) * std::cos(glm::radians(ui_camera_pitch));
	front.y = std::sin(glm::radians(ui_camera_pitch));
	front.z = std::sin(glm::radians(ui_camera_yaw)) * std::cos(glm::radians(ui_camera_pitch));
	front = glm::normalize(front);

	const glm::mat4 view = glm::lookAt(
		ui_camera_position,
		ui_camera_position + front,
		glm::vec3(0.0f, 1.0f, 0.0f)
	);

	glm::mat4 projection;
	if (ui_use_perspective) {
		projection = glm::perspective(glm::radians(ui_fov_deg), aspect, 0.1f, 100.0f);
	} else {
		const float h = ui_ortho_height;
		const float w = h * aspect;
		projection = glm::ortho(-w, w, -h, h, 0.1f, 100.0f);
	}
	projection[1][1] *= -1.0f;

	line_vertices.clear();
	for (const auto& spot : spot_lights) {
		glm::vec3 dir = glm::normalize(spot.direction);
		glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f);
		if (glm::abs(glm::dot(dir, up)) > 0.99f) {
			up = glm::vec3(1.0f, 0.0f, 0.0f);
		}

		glm::vec3 right = glm::normalize(glm::cross(dir, up));
		up = glm::normalize(glm::cross(right, dir));

		float length = 2.0f;
		float angle = glm::acos(glm::clamp(spot.outer_angle_cos, -1.0f, 1.0f));
		float radius = length * glm::tan(angle);

		glm::vec3 tip = spot.position;
		glm::vec3 center = tip + dir * length;

		glm::vec3 p1 = center + right * radius;
		glm::vec3 p2 = center - right * radius;
		glm::vec3 p3 = center + up * radius;
		glm::vec3 p4 = center - up * radius;

		line_vertices.push_back({tip}); line_vertices.push_back({p1});
		line_vertices.push_back({tip}); line_vertices.push_back({p2});
		line_vertices.push_back({tip}); line_vertices.push_back({p3});
		line_vertices.push_back({tip}); line_vertices.push_back({p4});
	}

	if (!line_vertices.empty()) {
		std::memcpy(vk_line_mapped, line_vertices.data(), sizeof(LineVertex) * line_vertices.size());
	}

	vk_scene_uniform_mapped->view_projection = projection * view;
	vk_scene_uniform_mapped->camera_position = glm::vec4(ui_camera_position, 1.0f);
	vk_scene_uniform_mapped->directional_light_direction = 
		glm::vec4(ui_directional_light_direction, 0.0f);
	vk_scene_uniform_mapped->directional_light_color = 
		glm::vec4(ui_directional_light_color, 1.0f);
	vk_scene_uniform_mapped->ambient_light = glm::vec4(ui_ambient_light, 1.0f);
	vk_scene_uniform_mapped->point_light_count = 
		static_cast<uint32_t>(point_lights.size());
	vk_scene_uniform_mapped->spot_light_count = 
		static_cast<uint32_t>(spot_lights.size());

	const glm::vec3 light_dir_norm = glm::normalize(ui_directional_light_direction);
	glm::vec3 up_vec = glm::vec3(0.0f, 1.0f, 0.0f);
	if (glm::abs(glm::dot(light_dir_norm, up_vec)) > 0.99f) {
		up_vec = glm::vec3(1.0f, 0.0f, 0.0f);
	}
	const float ortho_size    = ui_shadow_ortho_size;
	const float sun_distance  = ortho_size * 2.0f + 10.0f;
	const glm::mat4 light_view = glm::lookAt(
		-light_dir_norm * sun_distance,
		glm::vec3(0.0f),
		up_vec
	);
	const glm::mat4 light_proj = glm::ortho(
		-ortho_size, ortho_size,
		-ortho_size, ortho_size,
		0.1f, sun_distance + ortho_size * 2.0f + 10.0f
	);
	vk_shadow_uniform_mapped->shadow_projection = light_proj * light_view;
	vk_scene_uniform_mapped->sun_view_projection  = light_proj * light_view;
	if (!spot_lights.empty()) {
		const glm::vec3 spot_pos = spot_lights[0].position;
		glm::vec3 spot_dir = glm::normalize(spot_lights[0].direction);
		glm::vec3 spot_up = glm::vec3(0.0f, 1.0f, 0.0f);
		if (glm::abs(glm::dot(spot_dir, spot_up)) > 0.99f) {
			spot_up = glm::vec3(1.0f, 0.0f, 0.0f);
		}
		const glm::mat4 spot_view = glm::lookAt(spot_pos, spot_pos + spot_dir, spot_up);

		const float half_fov = glm::acos(glm::clamp(spot_lights[0].outer_angle_cos, -1.0f, 1.0f));
		const float fov_rad = half_fov * 2.0f;
		const glm::mat4 spot_proj = glm::perspective(fov_rad, 1.0f, 0.1f, 100.0f);

		vk_spot_shadow_uniform_mapped->shadow_projection = spot_proj * spot_view;
		vk_scene_uniform_mapped->spot_view_projection    = spot_proj * spot_view;
	} else {
		vk_scene_uniform_mapped->spot_view_projection = glm::mat4(1.0f);
	}
	vk_scene_uniform_mapped->spot_shadow_enabled = ui_spot_shadow_enabled ? 1u : 0u;

	if (!point_lights.empty()) {
		std::memcpy(
			vk_point_light_mapped, 
			point_lights.data(), 
			sizeof(PointLight) * point_lights.size()
		);
	}
	if (!spot_lights.empty()) {
		std::memcpy(
			vk_spot_light_mapped, 
			spot_lights.data(), 
			sizeof(SpotLight) * spot_lights.size()
		);
	}

	for (uint32_t i = 0; i < object_count; ++i) {
		const Transform& t = ui_transform[i];

		glm::mat4 model = glm::translate(glm::mat4(1.0f), t.position);
		model = glm::rotate(
			model, glm::radians(t.rotation_deg.x), glm::vec3(1.0f, 0.0f, 0.0f));
		model = glm::rotate(
			model, glm::radians(t.rotation_deg.y), glm::vec3(0.0f, 1.0f, 0.0f));
		model = glm::rotate(
			model, glm::radians(t.rotation_deg.z), glm::vec3(0.0f, 0.0f, 1.0f));
		model = glm::scale(model, t.scale);

		ModelUniform* u = reinterpret_cast<ModelUniform*>(
			vk_model_uniform_mapped + VkDeviceSize(i) * vk_model_uniform_sizeof
		);
		u->model    = model;
		u->albedo   = ui_color[i];
		u->specular = glm::vec4(ui_specular[i], 0.0f);
		u->alpha    = ui_alpha[i];
	}

	floor_model = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.0f, 0.0f))
	            * glm::scale(glm::mat4(1.0f), glm::vec3(20.0f, 20.0f, 20.0f));

	{
		ModelUniform* u = reinterpret_cast<ModelUniform*>(
			vk_model_uniform_mapped + VkDeviceSize(2) * vk_model_uniform_sizeof);
		u->model    = floor_model;
		u->albedo   = glm::vec4(1.0f);
		u->specular = glm::vec4(1.0f, 1.0f, 1.0f, 0.0f);
		u->alpha    = 32.0f;
	}

	drawUI();
}

void render(const graphics::internal::FrameData& fd) {
	const auto& context = graphics::internal::context;

	vkResetCommandBuffer(fd.command_buffer, 0);

	const VkCommandBufferBeginInfo begin_info = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
	};
	vkBeginCommandBuffer(fd.command_buffer, &begin_info);

	{
		const VkImageMemoryBarrier to_depth = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
			.srcAccessMask = 0,
			.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			.newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image = shadow_image,
			.subresourceRange = {
				.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
				.baseMipLevel = 0, .levelCount = 1,
				.baseArrayLayer = 0, .layerCount = 1,
			},
		};
		vkCmdPipelineBarrier(fd.command_buffer,
			VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
			0, 0, nullptr, 0, nullptr, 1, &to_depth);

		const VkRenderingAttachmentInfo depth_attachment = {
			.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
			.imageView = shadow_image_view,
			.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.clearValue = { .depthStencil = { 1.0f, 0 } },
		};
		const VkRenderingInfo rendering_info = {
			.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
			.renderArea = { .offset = {0, 0}, .extent = { shadow_map_size, shadow_map_size } },
			.layerCount = 1,
			.colorAttachmentCount = 0,
			.pColorAttachments = nullptr,
			.pDepthAttachment = &depth_attachment,
			.pStencilAttachment = nullptr,
		};
		vkCmdBeginRendering(fd.command_buffer, &rendering_info);

		const VkViewport shadow_viewport = {
			.x = 0.0f, .y = 0.0f,
			.width = float(shadow_map_size),
			.height = float(shadow_map_size),
			.minDepth = 0.0f, .maxDepth = 1.0f,
		};
		vkCmdSetViewport(fd.command_buffer, 0, 1, &shadow_viewport);

		const VkRect2D shadow_scissor = {
			.offset = {0, 0},
			.extent = { shadow_map_size, shadow_map_size },
		};
		vkCmdSetScissor(fd.command_buffer, 0, 1, &shadow_scissor);

		vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_shadow_pipeline);

		vkCmdSetDepthBias(fd.command_buffer, ui_shadow_depth_bias, 0.0f, 1.75f);

		const VkDeviceSize shadow_vertex_offset = 0;
		vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vk_vertex_buffer, &shadow_vertex_offset);
		vkCmdBindIndexBuffer(fd.command_buffer, vk_index_buffer, 0, VK_INDEX_TYPE_UINT32);

		vkCmdBindDescriptorSets(
			fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			vk_shadow_pipeline_layout, 0, 1, &vk_shadow_descriptor_set, 0, nullptr
		);

		const uint32_t shadow_index_count = static_cast<uint32_t>(sphere_indices.size());
		const uint32_t num_textures = static_cast<uint32_t>(g_textures.size());

		for (uint32_t i = 0; i < object_count; ++i) {
			const uint32_t dynamic_offset = static_cast<uint32_t>(
				VkDeviceSize(i) * vk_model_uniform_sizeof);

			const Material& mat = ui_model_materials[i];
			const uint32_t mat_id = mat.albedo_idx +
			                        (mat.specular_idx * num_textures) +
			                        (mat.emissive_idx * num_textures * num_textures);

			vkCmdBindDescriptorSets(
				fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk_shadow_pipeline_layout, 1, 1,
				&vk_material_descriptor_sets[mat_id],
				1, &dynamic_offset
			);

			vkCmdDrawIndexed(fd.command_buffer, shadow_index_count, 1, 0, 0, 0);
		}

		{
			const uint32_t floor_dyn_offset = static_cast<uint32_t>(
				VkDeviceSize(2) * vk_model_uniform_sizeof);
			const uint32_t num_tex = static_cast<uint32_t>(g_textures.size());
			const uint32_t floor_mat_id = 0 + (1 * num_tex) + (1 * num_tex * num_tex);

			vkCmdBindDescriptorSets(
				fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk_shadow_pipeline_layout, 1, 1,
				&vk_material_descriptor_sets[floor_mat_id],
				1, &floor_dyn_offset
			);

			const VkDeviceSize floor_vb_offset = 0;
			vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vk_floor_vertex_buffer, &floor_vb_offset);
			vkCmdBindIndexBuffer(fd.command_buffer, vk_floor_index_buffer, 0, VK_INDEX_TYPE_UINT32);
			vkCmdDrawIndexed(fd.command_buffer,
				static_cast<uint32_t>(floor_indices.size()), 1, 0, 0, 0);
		}

		vkCmdEndRendering(fd.command_buffer);

		const VkImageMemoryBarrier to_read = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
			.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
			.oldLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
			.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image = shadow_image,
			.subresourceRange = {
				.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
				.baseMipLevel = 0, .levelCount = 1,
				.baseArrayLayer = 0, .layerCount = 1,
			},
		};
		vkCmdPipelineBarrier(fd.command_buffer,
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			0, 0, nullptr, 0, nullptr, 1, &to_read);
	}

	if (ui_spot_shadow_enabled && !spot_lights.empty()) {
		const VkImageMemoryBarrier to_depth = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
			.srcAccessMask = 0,
			.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
			.newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image = spot_shadow_image,
			.subresourceRange = {
				.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
				.baseMipLevel = 0, .levelCount = 1,
				.baseArrayLayer = 0, .layerCount = 1,
			},
		};
		vkCmdPipelineBarrier(fd.command_buffer,
			VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT,
			0, 0, nullptr, 0, nullptr, 1, &to_depth);

		const VkRenderingAttachmentInfo depth_attachment = {
			.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
			.imageView = spot_shadow_image_view,
			.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.clearValue = { .depthStencil = { 1.0f, 0 } },
		};
		const VkRenderingInfo rendering_info = {
			.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
			.renderArea = { .offset = {0, 0}, .extent = { spot_shadow_map_size, spot_shadow_map_size } },
			.layerCount = 1,
			.colorAttachmentCount = 0,
			.pColorAttachments = nullptr,
			.pDepthAttachment = &depth_attachment,
			.pStencilAttachment = nullptr,
		};
		vkCmdBeginRendering(fd.command_buffer, &rendering_info);

		const VkViewport spot_viewport = {
			.x = 0.0f, .y = 0.0f,
			.width = float(spot_shadow_map_size),
			.height = float(spot_shadow_map_size),
			.minDepth = 0.0f, .maxDepth = 1.0f,
		};
		vkCmdSetViewport(fd.command_buffer, 0, 1, &spot_viewport);

		const VkRect2D spot_scissor = {
			.offset = {0, 0},
			.extent = { spot_shadow_map_size, spot_shadow_map_size },
		};
		vkCmdSetScissor(fd.command_buffer, 0, 1, &spot_scissor);

		vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_shadow_pipeline);
		vkCmdSetDepthBias(fd.command_buffer, ui_shadow_depth_bias, 0.0f, 1.75f);

		const VkDeviceSize vertex_offset = 0;
		vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vk_vertex_buffer, &vertex_offset);
		vkCmdBindIndexBuffer(fd.command_buffer, vk_index_buffer, 0, VK_INDEX_TYPE_UINT32);

		vkCmdBindDescriptorSets(
			fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			vk_shadow_pipeline_layout, 0, 1, &vk_spot_shadow_descriptor_set, 0, nullptr
		);

		const uint32_t spot_index_count = static_cast<uint32_t>(sphere_indices.size());
		const uint32_t num_tex = static_cast<uint32_t>(g_textures.size());

		for (uint32_t i = 0; i < object_count; ++i) {
			const uint32_t dynamic_offset = static_cast<uint32_t>(
				VkDeviceSize(i) * vk_model_uniform_sizeof);

			const Material& mat = ui_model_materials[i];
			const uint32_t mat_id = mat.albedo_idx +
			                        (mat.specular_idx * num_tex) +
			                        (mat.emissive_idx * num_tex * num_tex);

			vkCmdBindDescriptorSets(
				fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk_shadow_pipeline_layout, 1, 1,
				&vk_material_descriptor_sets[mat_id],
				1, &dynamic_offset
			);
			vkCmdDrawIndexed(fd.command_buffer, spot_index_count, 1, 0, 0, 0);
		}

		{
			const uint32_t floor_dyn_offset = static_cast<uint32_t>(
				VkDeviceSize(2) * vk_model_uniform_sizeof);
			const uint32_t floor_mat_id = 0 + (1 * num_tex) + (1 * num_tex * num_tex);

			vkCmdBindDescriptorSets(
				fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk_shadow_pipeline_layout, 1, 1,
				&vk_material_descriptor_sets[floor_mat_id],
				1, &floor_dyn_offset
			);

			const VkDeviceSize floor_vb_offset = 0;
			vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vk_floor_vertex_buffer, &floor_vb_offset);
			vkCmdBindIndexBuffer(fd.command_buffer, vk_floor_index_buffer, 0, VK_INDEX_TYPE_UINT32);
			vkCmdDrawIndexed(fd.command_buffer,
				static_cast<uint32_t>(floor_indices.size()), 1, 0, 0, 0);
		}

		vkCmdEndRendering(fd.command_buffer);

		const VkImageMemoryBarrier to_read = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
			.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
			.dstAccessMask = VK_ACCESS_SHADER_READ_BIT,
			.oldLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
			.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image = spot_shadow_image,
			.subresourceRange = {
				.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT,
				.baseMipLevel = 0, .levelCount = 1,
				.baseArrayLayer = 0, .layerCount = 1,
			},
		};
		vkCmdPipelineBarrier(fd.command_buffer,
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			0, 0, nullptr, 0, nullptr, 1, &to_read);
	}

	const VkClearValue clear_values[] = {
		{ .color = { .float32 = { 0.1f, 0.1f, 0.1f, 1.0f } } },
		{ .depthStencil = { 1.0f, 0 } },
	};

	const VkRenderPassBeginInfo render_pass_begin = {
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
		.renderPass = context.render_pass,
		.framebuffer = fd.framebuffer,
		.renderArea = { .extent = context.swapchain_extent },
		.clearValueCount = 2,
		.pClearValues = clear_values,
	};
	vkCmdBeginRenderPass(fd.command_buffer, &render_pass_begin, VK_SUBPASS_CONTENTS_INLINE);

	const VkViewport viewport = {
		.x = 0.0f,
		.y = 0.0f,
		.width = float(context.swapchain_extent.width),
		.height = float(context.swapchain_extent.height),
		.minDepth = 0.0f,
		.maxDepth = 1.0f,
	};
	vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);

	const VkRect2D scissor = { 
		.offset = { 0, 0 }, 
		.extent = context.swapchain_extent 
	};
	vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);

	vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_pipeline);

	const VkDeviceSize vertex_offset = 0;
	vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vk_vertex_buffer, &vertex_offset);
	vkCmdBindIndexBuffer(fd.command_buffer, vk_index_buffer, 0, VK_INDEX_TYPE_UINT32);

	const uint32_t index_count = static_cast<uint32_t>(sphere_indices.size());

	vkCmdBindDescriptorSets(
		fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk_pipeline_layout, 0, 1, &vk_scene_descriptor_set, 0, nullptr
	);

	for (uint32_t i = 0; i < object_count; ++i) {
		const uint32_t dynamic_offset = static_cast<uint32_t>(
			VkDeviceSize(i) * vk_model_uniform_sizeof
		);

		const uint32_t num_textures = static_cast<uint32_t>(g_textures.size());

		const Material& mat = ui_model_materials[i];
		const uint32_t mat_id = mat.albedo_idx + 
		                        (mat.specular_idx * num_textures) + 
		                        (mat.emissive_idx * num_textures * num_textures);

		vkCmdBindDescriptorSets(
			fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			vk_pipeline_layout, 1, 1,
			&vk_material_descriptor_sets[mat_id],
			1, &dynamic_offset
		);

		PushData pc = {};
		pc.effect_type = ui_nontrivial_sampling[i] ? 1 : 0;
		pc.time = ui_current_time;
		
		vkCmdPushConstants(
			fd.command_buffer, vk_pipeline_layout,
			VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
			0, sizeof(PushData), &pc
		);

		vkCmdDrawIndexed(fd.command_buffer, index_count, 1, 0, 0, 0);
	}

	{
		const uint32_t floor_dyn_offset = static_cast<uint32_t>(
			VkDeviceSize(2) * vk_model_uniform_sizeof);
		const uint32_t num_tex = static_cast<uint32_t>(g_textures.size());
		const uint32_t floor_mat_id = 0 + (1 * num_tex) + (1 * num_tex * num_tex);

		vkCmdBindDescriptorSets(
			fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			vk_pipeline_layout, 1, 1,
			&vk_material_descriptor_sets[floor_mat_id],
			1, &floor_dyn_offset
		);

		PushData pc = {};
		pc.model = floor_model;
		pc.effect_type = 0;
		pc.time = ui_current_time;
		vkCmdPushConstants(
			fd.command_buffer, vk_pipeline_layout,
			VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
			0, sizeof(PushData), &pc
		);

		const VkDeviceSize floor_vb_offset = 0;
		vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vk_floor_vertex_buffer, &floor_vb_offset);
		vkCmdBindIndexBuffer(fd.command_buffer, vk_floor_index_buffer, 0, VK_INDEX_TYPE_UINT32);
		vkCmdDrawIndexed(fd.command_buffer,
			static_cast<uint32_t>(floor_indices.size()), 1, 0, 0, 0);
	}

	glm::mat4 marker_scale = glm::scale(glm::mat4(1.0f), glm::vec3(0.15f));

	if (ui_show_point_lights && !point_lights.empty()) {
		vkCmdBindPipeline(
			fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_marker_sphere_pipeline);
		vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vk_vertex_buffer, &vertex_offset);
		vkCmdBindIndexBuffer(fd.command_buffer, vk_index_buffer, 0, VK_INDEX_TYPE_UINT32);

		for (const auto& light : point_lights) {
			PushData pc = {};
			pc.model = glm::translate(glm::mat4(1.0f), light.position) * marker_scale;
			pc.color = glm::vec4(light.color, 1.0f);
			vkCmdPushConstants(
				fd.command_buffer, vk_pipeline_layout,
				VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
				0, sizeof(pc), &pc
			);
			vkCmdDrawIndexed(fd.command_buffer, index_count, 1, 0, 0, 0);
		}
	}

	if (ui_show_spot_lights) {
		if (!spot_lights.empty()) {
			vkCmdBindPipeline(
				fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_marker_sphere_pipeline);
			vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vk_vertex_buffer, &vertex_offset);
			vkCmdBindIndexBuffer(fd.command_buffer, vk_index_buffer, 0, VK_INDEX_TYPE_UINT32);

			for (const auto& light : spot_lights) {
				PushData pc = {};
				pc.model = glm::translate(glm::mat4(1.0f), light.position) * marker_scale;
				pc.color = glm::vec4(light.color, 1.0f);
				vkCmdPushConstants(
					fd.command_buffer, vk_pipeline_layout,
					VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
					0, sizeof(pc), &pc
				);
				vkCmdDrawIndexed(fd.command_buffer, index_count, 1, 0, 0, 0);
			}
		}

		if (!line_vertices.empty()) {
			vkCmdBindPipeline(
				fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk_marker_line_pipeline);
			vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vk_line_buffer, &vertex_offset);

			PushData pc = { 
				glm::mat4(1.0f), 
				glm::vec4(1.0f, 1.0f, 1.0f, 1.0f) 
			};
			vkCmdPushConstants(
				fd.command_buffer, vk_pipeline_layout,
				VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
				0, sizeof(pc), &pc
			);
			vkCmdDraw(
				fd.command_buffer, static_cast<uint32_t>(line_vertices.size()), 1, 0, 0);
		}
	}

	vkCmdEndRenderPass(fd.command_buffer);
	vkEndCommandBuffer(fd.command_buffer);
}

} // namespace application