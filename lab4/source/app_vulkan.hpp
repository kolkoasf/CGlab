#pragma once

namespace application {

bool createLineBuffer();
bool createSphereBuffers();
bool createFloorBuffers();
bool createUniformBuffers();
bool createShadowMap();
bool createSpotShadowMap();
bool createDescriptorSetLayouts();
bool createDescriptorPool();
bool allocateDescriptorSets();
void writeDescriptorSets();
bool createPipelineLayout();
bool createGraphicsPipeline();
bool createMarkerPipelines();
bool createShadowPipeline();
void destroyVulkanResources();

} // namespace application