#pragma once

#include <cstdint>
#include <vector>
#include <string>
#include <glm/glm.hpp>
#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>

namespace application {

struct Vertex {
	glm::vec3 position;
	glm::vec3 normal;
	glm::vec2 uv;
};

constexpr int sphere_stacks = 9;
constexpr int sphere_slices = 9;
constexpr uint32_t object_count = 2;
constexpr uint32_t MAX_POINT_LIGHTS = 32;
constexpr uint32_t MAX_SPOT_LIGHTS = 32;

struct SceneUniforms {
	glm::mat4 view_projection;
	glm::vec4 camera_position;
	glm::vec4 directional_light_direction;
	glm::vec4 directional_light_color;
	glm::vec4 ambient_light;
	uint32_t point_light_count;
	uint32_t spot_light_count;
	uint32_t spot_shadow_enabled;
	uint32_t _pad0;
	glm::mat4 sun_view_projection;
	glm::mat4 spot_view_projection;
};

struct ModelUniform {
	glm::mat4 model;
	glm::vec4 albedo;
	glm::vec4 specular;
	float alpha;
	float _padding[3];
};

struct PointLight {
	glm::vec3 position;
	float intensity;
	glm::vec3 color;
	float _padding;
};

struct SpotLight {
	glm::vec3 position;
	float intensity;
	glm::vec3 direction;
	float inner_angle_cos;
	glm::vec3 color;
	float outer_angle_cos;
};

struct ShadowUniforms {
	glm::mat4 shadow_projection;
};

struct Texture {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDeviceSize staging_offset = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

struct Material {
	int albedo_idx;
	int specular_idx;
	int emissive_idx;
};

constexpr uint32_t MAX_MATERIALS = 64;

constexpr VkDeviceSize STAGING_BUFFER_SIZE = 128ULL * 1024ULL * 1024ULL;
constexpr uint32_t MAX_TEXTURES = 16;

struct LineVertex {
	glm::vec3 position;
};

struct Transform {
	glm::vec3 position;
	glm::vec3 rotation_deg;
	glm::vec3 scale;
};

struct Animation {
	bool playing;
	float speed;
	float radius;
	float height;
	float spin_speed;
};

struct PushData {
	glm::mat4 model;
	glm::vec4 color;
	int effect_type;
	float time;
	float _padding[2];
};

// Global state
extern std::vector<PointLight> point_lights;
extern std::vector<SpotLight> spot_lights;
extern bool ui_show_point_lights;
extern bool ui_show_spot_lights;

extern std::vector<Vertex> sphere_vertices;
extern std::vector<uint32_t> sphere_indices;
extern std::vector<Texture> g_textures;
extern std::vector<LineVertex> line_vertices;

extern VkBuffer vk_vertex_buffer;
extern VmaAllocation vma_vertex_buffer;
extern VkBuffer vk_index_buffer;
extern VmaAllocation vma_index_buffer;

extern VkBuffer vk_scene_uniform_buffer;
extern VmaAllocation vma_scene_uniform_buffer;
extern SceneUniforms* vk_scene_uniform_mapped;

constexpr uint32_t MAX_MODELS = 64;
extern VkBuffer vk_model_uniform_buffer;
extern VmaAllocation vma_model_uniform_buffer;
extern uint8_t* vk_model_uniform_mapped;
extern VkDeviceSize vk_model_uniform_sizeof;

extern VkBuffer vk_point_light_buffer;
extern VmaAllocation vma_point_light_buffer;
extern void* vk_point_light_mapped;

extern VkBuffer vk_spot_light_buffer;
extern VmaAllocation vma_spot_light_buffer;
extern void* vk_spot_light_mapped;

extern VkBuffer vk_shadow_uniform_buffer;
extern VmaAllocation vma_shadow_uniform_buffer;
extern ShadowUniforms* vk_shadow_uniform_mapped;

extern VkBuffer vk_staging_buffer;
extern VmaAllocation vma_staging_buffer;
extern uint8_t* vk_staging_mapped;

extern VkBuffer vk_line_buffer;
extern VmaAllocation vma_line_buffer;
extern void* vk_line_mapped;

extern VkDeviceSize vk_staging_offset;
extern VkDeviceSize vk_vertex_staging_offset;
extern VkDeviceSize vk_index_staging_offset;
extern VkDeviceSize vk_vertex_size;
extern VkDeviceSize vk_index_size;

extern VkDescriptorSetLayout vk_scene_descriptor_set_layout;
extern VkDescriptorSetLayout vk_model_descriptor_set_layout;
extern VkDescriptorPool vk_descriptor_pool;
extern VkDescriptorSet vk_scene_descriptor_set;

extern VkPipelineLayout vk_pipeline_layout;
extern VkPipeline vk_pipeline;
extern VkPipeline vk_marker_sphere_pipeline;
extern VkPipeline vk_marker_line_pipeline;

extern VkDescriptorSetLayout vk_shadow_descriptor_set_layout;
extern VkDescriptorSet vk_shadow_descriptor_set;

extern VkPipelineLayout vk_shadow_pipeline_layout;
extern VkPipeline vk_shadow_pipeline;

constexpr uint32_t shadow_map_size = 4096;
extern VkFormat shadow_image_format;
extern VkImage shadow_image;
extern VmaAllocation shadow_image_allocation;
extern VkImageView shadow_image_view;
extern VkSampler shadow_sampler;

constexpr uint32_t spot_shadow_map_size = 2048;
extern VkImage       spot_shadow_image;
extern VmaAllocation spot_shadow_image_allocation;
extern VkImageView   spot_shadow_image_view;
extern VkBuffer        vk_spot_shadow_uniform_buffer;
extern VmaAllocation   vma_spot_shadow_uniform_buffer;
extern ShadowUniforms* vk_spot_shadow_uniform_mapped;
extern VkDescriptorSet vk_spot_shadow_descriptor_set;
extern bool ui_spot_shadow_enabled;

extern std::vector<Vertex>   floor_vertices;
extern std::vector<uint32_t> floor_indices;
extern VkBuffer              vk_floor_vertex_buffer;
extern VmaAllocation         vma_floor_vertex_buffer;
extern VkBuffer              vk_floor_index_buffer;
extern VmaAllocation         vma_floor_index_buffer;
extern glm::mat4             floor_model;

extern Material ui_model_materials[object_count];
extern std::vector<std::string> ui_texture_names;
extern VkDescriptorSet vk_material_descriptor_sets[MAX_MATERIALS];

extern bool ui_nontrivial_sampling[object_count];
extern float ui_current_time;
extern bool ui_use_perspective;
extern float ui_fov_deg;
extern float ui_ortho_height;
extern glm::vec3 ui_camera_position;
extern float ui_camera_yaw;
extern float ui_camera_pitch;

extern Transform ui_transform[object_count];
extern glm::vec3 ui_directional_light_direction;
extern glm::vec3 ui_directional_light_color;
extern glm::vec3 ui_ambient_light;
extern glm::vec3 ui_specular[object_count];
extern float ui_alpha[object_count];
extern glm::vec4 ui_color[object_count];

extern float ui_shadow_ortho_size;
extern float ui_shadow_depth_bias;

extern Animation ui_animation;
extern float ui_animation_time;

} // namespace application