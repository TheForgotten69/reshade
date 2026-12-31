
#pragma once

#include <stdint.h>

#if defined(_WIN32) && defined(RESHADE_API_LIBRARY_EXPORT)
	#define RESHADE_VULKAN_INTEROP_DECL __declspec(dllexport)
#elif defined(__GNUC__)
	#define RESHADE_VULKAN_INTEROP_DECL __attribute__((visibility("default")))
#else
	#define RESHADE_VULKAN_INTEROP_DECL
#endif

#ifdef __cplusplus
extern "C" {
#endif

RESHADE_VULKAN_INTEROP_DECL void ReShadeVulkanRequestDeviceExtension(const char *name);

RESHADE_VULKAN_INTEROP_DECL void ReShadeVulkanHideDeviceExtension(const char *name);

RESHADE_VULKAN_INTEROP_DECL uint32_t ReShadeVulkanRequestQueue(uint32_t queue_flags);

struct ReShadeVulkanQueue
{
	void *queue;
	uint32_t family_index;
};

struct ReShadeVulkanDeviceInterop
{
	uint32_t size;
	void *instance;
	void *physical_device;
	void *(*get_instance_proc_addr)(void *instance, const char *name);
	void *(*get_device_proc_addr)(void *device, const char *name);
	uint32_t api_version;
	uint32_t enabled_extension_count;
	const char *const *enabled_extensions;
	uint32_t buffer_device_address;
	uint32_t queue_count;
	const struct ReShadeVulkanQueue *queues;
	uint32_t queue_family_count;
	const uint32_t *queue_family_indices;
};

RESHADE_VULKAN_INTEROP_DECL uint32_t ReShadeVulkanGetDeviceInterop(void *device, struct ReShadeVulkanDeviceInterop *out);

RESHADE_VULKAN_INTEROP_DECL void *ReShadeVulkanGetMappedBuffer(void *device, uint64_t buffer);

RESHADE_VULKAN_INTEROP_DECL const void *ReShadeVulkanInterruptRendering(void *command_buffer);
RESHADE_VULKAN_INTEROP_DECL void ReShadeVulkanResumeRendering(void *command_buffer);

RESHADE_VULKAN_INTEROP_DECL void ReShadeVulkanRestoreState(void *command_buffer);

RESHADE_VULKAN_INTEROP_DECL void ReShadeVulkanObserveGraphicsPipelines(void (*observer)(void *device, const void *create_info, uint64_t pipeline, void *user_data), void *user_data);

RESHADE_VULKAN_INTEROP_DECL const uint32_t *ReShadeVulkanGetShaderModuleCode(void *device, uint64_t shader_module, uint32_t *word_count);

RESHADE_VULKAN_INTEROP_DECL uint32_t ReShadePresentEventFlushWaits(void);

#ifdef __cplusplus
}
#endif
