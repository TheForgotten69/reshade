/*
 * SPDX-License-Identifier: BSD-3-Clause OR MIT
 */

#pragma once

#include "vulkan_hooks.hpp"
#include "vulkan_impl_device.hpp"
#include "vulkan_impl_command_list.hpp"
#include "reshade_vulkan_interop.h"
#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace reshade::vulkan
{
	/// <summary>
	/// Adds the extensions, features and queues that add-ons requested to the creation of a device.
	/// The create info points into this object, so it has to stay alive until the device was created.
	/// </summary>
	class device_request
	{
	public:
		void add_extensions(const vulkan_instance &instance, VkPhysicalDevice physical_device, uint32_t api_version, const std::vector<const char *> &enabled_extensions, const std::function<bool(const char *name, bool required)> &add_extension);
		void add_queues(VkDeviceCreateInfo &create_info, const std::vector<VkQueueFamilyProperties> &queue_families);
		void register_device(const vulkan_device &device, VkPhysicalDevice physical_device, uint32_t api_version, const VkDeviceCreateInfo &create_info, bool buffer_device_address_enabled);

		bool buffer_device_address = false;
		bool optical_flow = false;

		// VkPhysicalDeviceOpticalFlowFeaturesNV
		struct
		{
			VkStructureType sType = static_cast<VkStructureType>(1000464000);
			void *pNext = nullptr;
			VkBool32 opticalFlow = VK_FALSE;
		} optical_flow_features;

	private:
		std::vector<std::string> _requested_extensions;
		std::vector<VkDeviceQueueCreateInfo> _queue_create_infos;
		std::vector<std::vector<float>> _queue_priorities;
		std::vector<ReShadeVulkanQueue> _added_queues;
		std::vector<uint32_t> _added_queue_indices;
	};

	void unregister_device_interop(VkDevice device);

	void notify_graphics_pipeline_observer(VkDevice device, const VkGraphicsPipelineCreateInfo &create_info, VkPipeline pipeline);

#if RESHADE_ADDON
	// Only external add-ons can restore state or interrupt rendering, so there is no need to record anything without any
	extern std::atomic<bool> g_record_application_state;

	void begin_recorded_state(object_data<VK_OBJECT_TYPE_COMMAND_BUFFER> *cmd_impl);
	void record_rendering(object_data<VK_OBJECT_TYPE_COMMAND_BUFFER> *cmd_impl, const VkRenderingInfo &rendering_info);

	inline application_state *get_recorded_state(const device_impl *device_impl, VkCommandBuffer cmd_list)
	{
		if (!g_record_application_state.load(std::memory_order_relaxed))
			return nullptr;

		application_state &state = device_impl->get_private_data_for_object<VK_OBJECT_TYPE_COMMAND_BUFFER>(cmd_list)->state;
		return state.recorded ? &state : nullptr;
	}
#else
	inline application_state *get_recorded_state(const device_impl *, VkCommandBuffer) { return nullptr; }
#endif
}
