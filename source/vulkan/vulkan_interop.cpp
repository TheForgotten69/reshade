/*
 * SPDX-License-Identifier: BSD-3-Clause OR MIT
 */

#include "vulkan_interop.hpp"
#include "vulkan_impl_type_convert.hpp"
#include "dll_log.hpp"
#if RESHADE_ADDON
#include "addon_manager.hpp"
#endif
#include "lockfree_linear_map.hpp"
#include <bitset>
#include <cstring> // std::strcmp
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>

extern lockfree_linear_map<void *, vulkan_instance, 16> g_vulkan_instances;
extern lockfree_linear_map<void *, reshade::vulkan::device_impl *, 8> g_vulkan_devices;

struct device_interop
{
	VkInstance instance;
	VkPhysicalDevice physical_device;
	PFN_vkGetInstanceProcAddr get_instance_proc_addr;
	PFN_vkGetDeviceProcAddr get_device_proc_addr;
	uint32_t api_version;
	bool buffer_device_address;
	std::vector<std::string> extension_names;
	std::vector<const char *> extensions;
	std::vector<ReShadeVulkanQueue> queues;
	std::vector<uint32_t> queue_families;
};

static std::mutex s_interop_mutex;
static std::vector<std::string> s_requested_device_extensions;
static std::vector<std::string> s_hidden_device_extensions;
static std::vector<uint32_t> s_requested_queues;
static std::unordered_map<VkDevice, device_interop> s_device_interop;

static std::shared_mutex s_mapped_memory_mutex;
static std::unordered_map<VkDeviceMemory, void *> s_mapped_memory;

template <typename T>
static size_t add_unique(std::vector<T> &list, const T &value)
{
	const auto it = std::find(list.begin(), list.end(), value);
	if (it != list.end())
		return it - list.begin();
	list.push_back(value);
	return list.size() - 1;
}

static bool choose_queue_family(const std::vector<VkQueueFamilyProperties> &families, VkQueueFlags required, std::vector<uint32_t> &used, const std::vector<bool> &special, uint32_t &out_family, uint32_t &out_index)
{
	constexpr VkQueueFlags video_decode_bit = 0x20, video_encode_bit = 0x40, optical_flow_bit = 0x100;

	uint32_t best = std::numeric_limits<uint32_t>::max(), best_score = std::numeric_limits<uint32_t>::max();
	for (uint32_t family = 0; family < families.size(); ++family)
	{
		const VkQueueFlags flags = families[family].queueFlags;
		if ((flags & required) != required || special[family] || used[family] >= families[family].queueCount)
			continue;

		// Prefer the most specialized family, and leave those with graphics support to the application
		const VkQueueFlags extra = flags & ~required & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | video_decode_bit | video_encode_bit | optical_flow_bit);
		const uint32_t score = static_cast<uint32_t>(std::bitset<32>(extra).count()) + ((extra & VK_QUEUE_GRAPHICS_BIT) != 0 ? 8u : 0u);
		if (score < best_score)
			best = family, best_score = score;
	}

	if (best == std::numeric_limits<uint32_t>::max())
		return false;
	out_family = best;
	out_index = used[best]++;
	return true;
}

void reshade::vulkan::device_request::add_extensions(const vulkan_instance &instance, VkPhysicalDevice physical_device, uint32_t api_version, const std::vector<const char *> &enabled_extensions, const std::function<bool(const char *name, bool required)> &add_extension)
{
	const auto query_features = [&](auto &features) {
		VkPhysicalDeviceFeatures2 features2 { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &features };
		if (const auto get_features2 = instance.dispatch_table.GetPhysicalDeviceFeatures2 != nullptr ? instance.dispatch_table.GetPhysicalDeviceFeatures2 : instance.dispatch_table.GetPhysicalDeviceFeatures2KHR)
			get_features2(physical_device, &features2);
	};

	{
		const std::lock_guard<std::mutex> lock(s_interop_mutex);
		_requested_extensions = s_requested_device_extensions;
	}

	for (const std::string &name : _requested_extensions)
	{
		if (name == VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME)
		{
			VkPhysicalDeviceBufferDeviceAddressFeatures supported { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES };
			query_features(supported);
			if (!supported.bufferDeviceAddress)
				log::message(log::level::warning, "Add-on requested buffer device address, which this device does not support.");
			else if (api_version >= VK_API_VERSION_1_2 || add_extension(name.c_str(), false))
				buffer_device_address = true;
			continue;
		}

		if (std::find(enabled_extensions.cbegin(), enabled_extensions.cend(), name) != enabled_extensions.cend())
			continue;

		const bool is_optical_flow = name == "VK_NV_optical_flow";
		if (is_optical_flow)
		{
			auto supported = optical_flow_features;
			query_features(supported);
			if (!supported.opticalFlow)
				continue;
		}

		if (add_extension(name.c_str(), false))
		{
			optical_flow |= is_optical_flow;
			log::message(log::level::info, "Enabled device extension \"%s\" requested by an add-on.", name.c_str());
		}
	}
}
void reshade::vulkan::device_request::add_queues(VkDeviceCreateInfo &create_info, const std::vector<VkQueueFamilyProperties> &queue_families)
{
	std::vector<uint32_t> requested_queues;
	{
		const std::lock_guard<std::mutex> lock(s_interop_mutex);
		requested_queues = s_requested_queues;
	}
	if (requested_queues.empty())
		return;

	_queue_create_infos.assign(create_info.pQueueCreateInfos, create_info.pQueueCreateInfos + create_info.queueCreateInfoCount);

	std::vector<uint32_t> used(queue_families.size(), 0);
	std::vector<bool> special(queue_families.size(), false);
	for (const VkDeviceQueueCreateInfo &info : _queue_create_infos)
	{
		used[info.queueFamilyIndex] += info.queueCount;
		if (info.flags != 0)
			special[info.queueFamilyIndex] = true;
	}

	std::vector<uint32_t> added_per_family(queue_families.size(), 0);
	for (const uint32_t flags : requested_queues)
	{
		uint32_t family = std::numeric_limits<uint32_t>::max(), index = 0;
		if (choose_queue_family(queue_families, flags, used, special, family, index))
		{
			added_per_family[family] += 1;
			log::message(log::level::info, "Adding a queue (flags 0x%x, family %u, index %u) requested by an add-on.", flags, family, index);
		}
		else
		{
			log::message(log::level::warning, "No queue family has room for a queue (flags 0x%x) requested by an add-on.", flags);
		}

		_added_queues.push_back({ nullptr, family });
		_added_queue_indices.push_back(index);
	}

	for (uint32_t family = 0; family < added_per_family.size(); ++family)
	{
		if (added_per_family[family] == 0)
			continue;

		auto info = std::find_if(_queue_create_infos.begin(), _queue_create_infos.end(),
			[family](const VkDeviceQueueCreateInfo &info) { return info.queueFamilyIndex == family; });
		if (info == _queue_create_infos.end())
		{
			_queue_create_infos.push_back({ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO });
			info = std::prev(_queue_create_infos.end());
			info->queueFamilyIndex = family;
		}

		std::vector<float> &priorities = _queue_priorities.emplace_back(info->pQueuePriorities, info->pQueuePriorities + info->queueCount);
		priorities.resize(info->queueCount + added_per_family[family], 1.0f);
		info->queueCount = static_cast<uint32_t>(priorities.size());
		info->pQueuePriorities = priorities.data();
	}

	create_info.queueCreateInfoCount = static_cast<uint32_t>(_queue_create_infos.size());
	create_info.pQueueCreateInfos = _queue_create_infos.data();
}
void reshade::vulkan::device_request::register_device(const vulkan_device &device, VkPhysicalDevice physical_device, uint32_t api_version, const VkDeviceCreateInfo &create_info, bool buffer_device_address_enabled)
{
	for (size_t i = 0; i < _added_queues.size(); ++i)
	{
		if (_added_queues[i].family_index == std::numeric_limits<uint32_t>::max())
			continue;

		VkQueue queue = VK_NULL_HANDLE;
		device.dispatch_table.GetDeviceQueue(device.handle, _added_queues[i].family_index, _added_queue_indices[i], &queue);
		if (queue != VK_NULL_HANDLE) // See 'vkCreateDevice' for why the dispatch pointer has to be set
			*reinterpret_cast<void **>(queue) = *reinterpret_cast<void **>(device.handle);
		_added_queues[i].queue = queue;
	}

	device_interop interop { device.instance_handle, physical_device, device.dispatch_table.GetInstanceProcAddr, device.dispatch_table.GetDeviceProcAddr, api_version, buffer_device_address_enabled };
	interop.queues = _added_queues;
	for (uint32_t i = 0; i < create_info.queueCreateInfoCount; ++i)
		add_unique(interop.queue_families, create_info.pQueueCreateInfos[i].queueFamilyIndex);
	interop.extension_names.assign(create_info.ppEnabledExtensionNames, create_info.ppEnabledExtensionNames + create_info.enabledExtensionCount);
	for (const std::string &name : interop.extension_names)
		interop.extensions.push_back(name.c_str());

	const std::lock_guard<std::mutex> lock(s_interop_mutex);
	s_device_interop[device.handle] = std::move(interop);
}

void reshade::vulkan::unregister_device_interop(VkDevice device)
{
	const std::lock_guard<std::mutex> lock(s_interop_mutex);
	s_device_interop.erase(device);
}

void ReShadeVulkanRequestDeviceExtension(const char *name)
{
	if (name == nullptr)
		return;
	const std::lock_guard<std::mutex> lock(s_interop_mutex);
	add_unique<std::string>(s_requested_device_extensions, name);
}
void ReShadeVulkanHideDeviceExtension(const char *name)
{
	if (name == nullptr)
		return;
	const std::lock_guard<std::mutex> lock(s_interop_mutex);
	add_unique<std::string>(s_hidden_device_extensions, name);
}
uint32_t ReShadeVulkanRequestQueue(uint32_t queue_flags)
{
	const std::lock_guard<std::mutex> lock(s_interop_mutex);
	return static_cast<uint32_t>(add_unique(s_requested_queues, queue_flags));
}

uint32_t ReShadeVulkanGetDeviceInterop(void *device, ReShadeVulkanDeviceInterop *out)
{
	// The queue members were added later, so do not write them if the caller does not know about them
	if (out == nullptr || out->size < offsetof(ReShadeVulkanDeviceInterop, queue_count))
		return 0;

	const std::lock_guard<std::mutex> lock(s_interop_mutex);
	const auto it = s_device_interop.find(static_cast<VkDevice>(device));
	if (it == s_device_interop.end())
		return 0;

	const device_interop &interop = it->second;
	out->instance = interop.instance;
	out->physical_device = interop.physical_device;
	out->get_instance_proc_addr = reinterpret_cast<void *(*)(void *, const char *)>(interop.get_instance_proc_addr);
	out->get_device_proc_addr = reinterpret_cast<void *(*)(void *, const char *)>(interop.get_device_proc_addr);
	out->api_version = interop.api_version;
	out->enabled_extension_count = static_cast<uint32_t>(interop.extensions.size());
	out->enabled_extensions = interop.extensions.data();
	out->buffer_device_address = interop.buffer_device_address ? 1 : 0;
	if (out->size >= sizeof(ReShadeVulkanDeviceInterop))
	{
		out->queue_count = static_cast<uint32_t>(interop.queues.size());
		out->queues = interop.queues.data();
		out->queue_family_count = static_cast<uint32_t>(interop.queue_families.size());
		out->queue_family_indices = interop.queue_families.data();
	}
	return 1;
}

VkResult VKAPI_CALL vkEnumerateDeviceExtensionProperties(VkPhysicalDevice physicalDevice, const char *pLayerName, uint32_t *pPropertyCount, VkExtensionProperties *pProperties)
{
	if (pLayerName != nullptr && 0 == std::strcmp(pLayerName, "VK_LAYER_reshade"))
	{
		*pPropertyCount = 0;
		return VK_SUCCESS;
	}

	RESHADE_VULKAN_GET_INSTANCE_DISPATCH_PTR(EnumerateDeviceExtensionProperties, physicalDevice);

	std::vector<std::string> hidden;
	{
		const std::lock_guard<std::mutex> lock(s_interop_mutex);
		hidden = s_hidden_device_extensions;
	}
	if (hidden.empty() || pLayerName != nullptr)
		return trampoline(physicalDevice, pLayerName, pPropertyCount, pProperties);

	uint32_t count = 0;
	VkResult result = trampoline(physicalDevice, nullptr, &count, nullptr);
	if (result != VK_SUCCESS)
		return result;
	std::vector<VkExtensionProperties> extensions(count);
	result = trampoline(physicalDevice, nullptr, &count, extensions.data());
	if (result != VK_SUCCESS && result != VK_INCOMPLETE)
		return result;
	extensions.resize(count);
	extensions.erase(std::remove_if(extensions.begin(), extensions.end(),
		[&hidden](const VkExtensionProperties &extension) { return std::find(hidden.begin(), hidden.end(), extension.extensionName) != hidden.end(); }), extensions.end());

	if (pProperties == nullptr)
	{
		*pPropertyCount = static_cast<uint32_t>(extensions.size());
		return VK_SUCCESS;
	}

	*pPropertyCount = std::min(*pPropertyCount, static_cast<uint32_t>(extensions.size()));
	std::copy_n(extensions.begin(), *pPropertyCount, pProperties);
	return *pPropertyCount < extensions.size() ? VK_INCOMPLETE : VK_SUCCESS;
}

static void track_mapped_memory(VkDeviceMemory memory, VkDeviceSize offset, void *data)
{
	const std::unique_lock<std::shared_mutex> lock(s_mapped_memory_mutex);
	s_mapped_memory[memory] = static_cast<uint8_t *>(data) - offset;
}
static void untrack_mapped_memory(VkDeviceMemory memory)
{
	const std::unique_lock<std::shared_mutex> lock(s_mapped_memory_mutex);
	s_mapped_memory.erase(memory);
}

VkResult VKAPI_CALL vkMapMemory(VkDevice device, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags, void **ppData)
{
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(MapMemory, g_vulkan_devices.at(dispatch_key_from_handle(device)));

	const VkResult result = trampoline(device, memory, offset, size, flags, ppData);
	if (result == VK_SUCCESS)
		track_mapped_memory(memory, offset, *ppData);
	return result;
}
VkResult VKAPI_CALL vkMapMemory2(VkDevice device, const VkMemoryMapInfo *pMemoryMapInfo, void **ppData)
{
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(MapMemory2, g_vulkan_devices.at(dispatch_key_from_handle(device)));

	const VkResult result = trampoline(device, pMemoryMapInfo, ppData);
	if (result == VK_SUCCESS)
		track_mapped_memory(pMemoryMapInfo->memory, pMemoryMapInfo->offset, *ppData);
	return result;
}
void     VKAPI_CALL vkUnmapMemory(VkDevice device, VkDeviceMemory memory)
{
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(UnmapMemory, g_vulkan_devices.at(dispatch_key_from_handle(device)));

	untrack_mapped_memory(memory);
	trampoline(device, memory);
}
VkResult VKAPI_CALL vkUnmapMemory2(VkDevice device, const VkMemoryUnmapInfo *pMemoryUnmapInfo)
{
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(UnmapMemory2, g_vulkan_devices.at(dispatch_key_from_handle(device)));

	untrack_mapped_memory(pMemoryUnmapInfo->memory);
	return trampoline(device, pMemoryUnmapInfo);
}
void     VKAPI_CALL vkFreeMemory(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks *pAllocator)
{
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(FreeMemory, g_vulkan_devices.at(dispatch_key_from_handle(device)));

	untrack_mapped_memory(memory);
	trampoline(device, memory, pAllocator);
}

static void (*s_graphics_pipeline_observer)(void *device, const void *create_info, uint64_t pipeline, void *user_data) = nullptr;
static void *s_graphics_pipeline_observer_data = nullptr;

void ReShadeVulkanObserveGraphicsPipelines(void (*observer)(void *device, const void *create_info, uint64_t pipeline, void *user_data), void *user_data)
{
	s_graphics_pipeline_observer_data = user_data;
	s_graphics_pipeline_observer = observer;
}
void reshade::vulkan::notify_graphics_pipeline_observer(VkDevice device, const VkGraphicsPipelineCreateInfo &create_info, VkPipeline pipeline)
{
	if (s_graphics_pipeline_observer != nullptr)
		s_graphics_pipeline_observer(device, &create_info, (uint64_t)pipeline, s_graphics_pipeline_observer_data);
}

uint32_t ReShadePresentEventFlushWaits()
{
	return 1;
}

#if RESHADE_ADDON
void *ReShadeVulkanGetMappedBuffer(void *device, uint64_t buffer)
{
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(static_cast<VkDevice>(device)));
	if (device_impl == nullptr || buffer == 0)
		return nullptr;

	const auto buffer_data = device_impl->get_private_data_for_object<VK_OBJECT_TYPE_BUFFER, true>((VkBuffer)buffer);
	if (buffer_data == nullptr || buffer_data->memory == VK_NULL_HANDLE)
		return nullptr;

	const std::shared_lock<std::shared_mutex> lock(s_mapped_memory_mutex);
	const auto it = s_mapped_memory.find(buffer_data->memory);
	return it != s_mapped_memory.end() ? static_cast<uint8_t *>(it->second) + buffer_data->memory_offset : nullptr;
}

const uint32_t *ReShadeVulkanGetShaderModuleCode(void *device, uint64_t shader_module, uint32_t *word_count)
{
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(static_cast<VkDevice>(device)));
	if (device_impl == nullptr || shader_module == 0 || word_count == nullptr)
		return nullptr;

	const auto module_data = device_impl->get_private_data_for_object<VK_OBJECT_TYPE_SHADER_MODULE, true>((VkShaderModule)shader_module);
	if (module_data == nullptr || module_data->spirv.empty())
		return nullptr;

	*word_count = static_cast<uint32_t>(module_data->spirv.size() / 4);
	return reinterpret_cast<const uint32_t *>(module_data->spirv.data());
}

std::atomic<bool> reshade::vulkan::g_record_application_state = false;

void reshade::vulkan::begin_recorded_state(object_data<VK_OBJECT_TYPE_COMMAND_BUFFER> *cmd_impl)
{
	const bool recorded = has_loaded_addons();
	if (recorded != g_record_application_state.load(std::memory_order_relaxed))
		g_record_application_state.store(recorded, std::memory_order_relaxed);

	if (recorded)
		cmd_impl->state = {};
	cmd_impl->state.recorded = recorded;
}
void reshade::vulkan::record_rendering(object_data<VK_OBJECT_TYPE_COMMAND_BUFFER> *cmd_impl, const VkRenderingInfo &rendering_info)
{
	if (cmd_impl->state.recorded)
		cmd_impl->rendering.record(rendering_info);
	else
		cmd_impl->rendering.info.sType = {};
}

// The application may set these too, but there are no add-on events for them
void VKAPI_CALL vkCmdSetScissorWithCount(VkCommandBuffer commandBuffer, uint32_t scissorCount, const VkRect2D *pScissors)
{
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(commandBuffer));
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(CmdSetScissorWithCount, device_impl);
	trampoline(commandBuffer, scissorCount, pScissors);
	if (const auto state = reshade::vulkan::get_recorded_state(device_impl, commandBuffer))
		state->set_scissors(0, scissorCount, pScissors, true);
}
void VKAPI_CALL vkCmdSetCullMode(VkCommandBuffer commandBuffer, VkCullModeFlags cullMode)
{
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(commandBuffer));
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(CmdSetCullMode, device_impl);
	trampoline(commandBuffer, cullMode);
	if (const auto state = reshade::vulkan::get_recorded_state(device_impl, commandBuffer))
		state->set(state->cull_mode, state->cull, cullMode);
}
void VKAPI_CALL vkCmdSetFrontFace(VkCommandBuffer commandBuffer, VkFrontFace frontFace)
{
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(commandBuffer));
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(CmdSetFrontFace, device_impl);
	trampoline(commandBuffer, frontFace);
	if (const auto state = reshade::vulkan::get_recorded_state(device_impl, commandBuffer))
		state->set(state->front_face, state->front, frontFace);
}
void VKAPI_CALL vkCmdSetDepthBiasEnable(VkCommandBuffer commandBuffer, VkBool32 depthBiasEnable)
{
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(commandBuffer));
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(CmdSetDepthBiasEnable, device_impl);
	trampoline(commandBuffer, depthBiasEnable);
	if (const auto state = reshade::vulkan::get_recorded_state(device_impl, commandBuffer))
		state->set(state->depth_bias_enable, state->depth_bias_enabled, depthBiasEnable);
}
void VKAPI_CALL vkCmdSetDepthBounds(VkCommandBuffer commandBuffer, float minDepthBounds, float maxDepthBounds)
{
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(commandBuffer));
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(CmdSetDepthBounds, device_impl);
	trampoline(commandBuffer, minDepthBounds, maxDepthBounds);
	if (const auto state = reshade::vulkan::get_recorded_state(device_impl, commandBuffer))
		state->set_depth_bounds(minDepthBounds, maxDepthBounds);
}
void VKAPI_CALL vkCmdSetDepthBoundsTestEnable(VkCommandBuffer commandBuffer, VkBool32 depthBoundsTestEnable)
{
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(commandBuffer));
	RESHADE_VULKAN_GET_DEVICE_DISPATCH_PTR(CmdSetDepthBoundsTestEnable, device_impl);
	trampoline(commandBuffer, depthBoundsTestEnable);
	if (const auto state = reshade::vulkan::get_recorded_state(device_impl, commandBuffer))
		state->set(state->depth_bounds_test, state->depth_bounds_tested, depthBoundsTestEnable);
}

void reshade::vulkan::application_state::restore(const GladVulkanContext &vk, VkCommandBuffer cmd_list) const
{
	if (graphics_pipeline != VK_NULL_HANDLE)
		vk.CmdBindPipeline(cmd_list, VK_PIPELINE_BIND_POINT_GRAPHICS, graphics_pipeline);

	for (uint32_t i = 0; i < std::size(vertex_buffers); ++i)
	{
		if ((vertex_buffer_mask & (1u << i)) == 0)
			continue;

		const vertex_buffer &binding = vertex_buffers[i];
		if (vertex_buffer_strides && vk.CmdBindVertexBuffers2 != nullptr)
			vk.CmdBindVertexBuffers2(cmd_list, i, 1, &binding.buffer, &binding.offset, binding.buffer != VK_NULL_HANDLE ? &binding.size : nullptr, &binding.stride);
		else
			vk.CmdBindVertexBuffers(cmd_list, i, 1, &binding.buffer, &binding.offset);
	}

	if ((set_mask & viewport) != 0)
	{
		if (viewports_with_count)
			vk.CmdSetViewportWithCount(cmd_list, viewport_count, viewports);
		else
			vk.CmdSetViewport(cmd_list, 0, viewport_count, viewports);
	}
	if ((set_mask & scissor) != 0)
	{
		if (scissors_with_count)
			vk.CmdSetScissorWithCount(cmd_list, scissor_count, scissors);
		else
			vk.CmdSetScissor(cmd_list, 0, scissor_count, scissors);
	}

	if ((set_mask & depth_bias) != 0)
		vk.CmdSetDepthBias(cmd_list, depth_bias_values[0], depth_bias_values[1], depth_bias_values[2]);
	if ((set_mask & depth_bias_enable) != 0)
		vk.CmdSetDepthBiasEnable(cmd_list, depth_bias_enabled);
	if ((set_mask & cull_mode) != 0)
		vk.CmdSetCullMode(cmd_list, cull);
	if ((set_mask & front_face) != 0)
		vk.CmdSetFrontFace(cmd_list, front);
	if ((set_mask & depth_bounds) != 0)
		vk.CmdSetDepthBounds(cmd_list, depth_bounds_values[0], depth_bounds_values[1]);
	if ((set_mask & depth_bounds_test) != 0)
		vk.CmdSetDepthBoundsTestEnable(cmd_list, depth_bounds_tested);
	if ((set_mask & depth_test) != 0)
		vk.CmdSetDepthTestEnable(cmd_list, depth_tested);
	if ((set_mask & depth_write) != 0)
		vk.CmdSetDepthWriteEnable(cmd_list, depth_written);
	if ((set_mask & depth_compare) != 0)
		vk.CmdSetDepthCompareOp(cmd_list, depth_compare_op);
	if ((set_mask & stencil_test) != 0)
		vk.CmdSetStencilTestEnable(cmd_list, stencil_tested);

	for (uint32_t i = 0; i < std::size(stencil); ++i)
	{
		const VkStencilFaceFlags face_mask = 1u << i;
		const stencil_face &face = stencil[i];
		if ((set_mask & stencil_op) != 0)
			vk.CmdSetStencilOp(cmd_list, face_mask, face.fail, face.pass, face.depth_fail, face.compare);
		if ((set_mask & stencil_compare_mask) != 0)
			vk.CmdSetStencilCompareMask(cmd_list, face_mask, face.compare_mask);
		if ((set_mask & stencil_write_mask) != 0)
			vk.CmdSetStencilWriteMask(cmd_list, face_mask, face.write_mask);
		if ((set_mask & stencil_reference) != 0)
			vk.CmdSetStencilReference(cmd_list, face_mask, face.reference);
	}
}

void reshade::vulkan::application_rendering::record(const VkRenderingInfo &rendering_info)
{
	interrupted = false;
	info = rendering_info;
	info.pColorAttachments = attachments;

	const auto record_attachment = [this](uint32_t index, const VkRenderingAttachmentInfo &attachment) {
		attachments[index] = attachment;
		if (const auto flags = static_cast<const attachment_flags_info *>(attachment.pNext))
		{
			constexpr VkStructureType attachment_flags_info_type = static_cast<VkStructureType>(1000630002);
			if (flags->sType != attachment_flags_info_type || flags->pNext != nullptr)
				return false;
			attachment_flags[index] = *flags;
			attachments[index].pNext = &attachment_flags[index];
		}
		return true;
	};

	// Extension structures cannot be copied generically, so an instance with any unknown ones cannot be interrupted
	bool supported = rendering_info.pNext == nullptr && rendering_info.colorAttachmentCount <= 8 && (rendering_info.flags & (VK_RENDERING_SUSPENDING_BIT | VK_RENDERING_RESUMING_BIT)) == 0;
	for (uint32_t i = 0; i < rendering_info.colorAttachmentCount && supported; ++i)
		supported = record_attachment(i, rendering_info.pColorAttachments[i]);
	if (supported && rendering_info.pDepthAttachment != nullptr)
	{
		supported = record_attachment(8, *rendering_info.pDepthAttachment);
		info.pDepthAttachment = &attachments[8];
	}
	if (supported && rendering_info.pStencilAttachment != nullptr)
	{
		supported = record_attachment(9, *rendering_info.pStencilAttachment);
		info.pStencilAttachment = &attachments[9];
	}

	if (!supported)
		info.sType = {};
}

void ReShadeVulkanRestoreState(void *command_buffer)
{
	const auto cmd_list = static_cast<VkCommandBuffer>(command_buffer);
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(cmd_list));
	if (device_impl == nullptr)
		return;

	if (const auto cmd_impl = device_impl->get_private_data_for_object<VK_OBJECT_TYPE_COMMAND_BUFFER, true>(cmd_list);
		cmd_impl != nullptr && cmd_impl->state.recorded)
		cmd_impl->state.restore(device_impl->_dispatch_table, cmd_list);
}

const void *ReShadeVulkanInterruptRendering(void *command_buffer)
{
	const auto cmd_list = static_cast<VkCommandBuffer>(command_buffer);
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(cmd_list));
	if (device_impl == nullptr || device_impl->_dispatch_table.CmdEndRendering == nullptr)
		return nullptr;

	const auto cmd_impl = device_impl->get_private_data_for_object<VK_OBJECT_TYPE_COMMAND_BUFFER, true>(cmd_list);
	if (cmd_impl == nullptr || cmd_impl->_is_in_render_pass != 3 || cmd_impl->rendering.info.sType != VK_STRUCTURE_TYPE_RENDERING_INFO)
		return nullptr;

	device_impl->_dispatch_table.CmdEndRendering(cmd_list);

	cmd_impl->_is_in_render_pass = 0;
	cmd_impl->rendering.interrupted = true;
	return &cmd_impl->rendering.info;
}
void ReShadeVulkanResumeRendering(void *command_buffer)
{
	const auto cmd_list = static_cast<VkCommandBuffer>(command_buffer);
	reshade::vulkan::device_impl *const device_impl = g_vulkan_devices.at(dispatch_key_from_handle(cmd_list));
	if (device_impl == nullptr)
		return;

	const auto cmd_impl = device_impl->get_private_data_for_object<VK_OBJECT_TYPE_COMMAND_BUFFER, true>(cmd_list);
	if (cmd_impl == nullptr || !cmd_impl->rendering.interrupted)
		return;

	for (VkRenderingAttachmentInfo &attachment : cmd_impl->rendering.attachments)
		if (attachment.loadOp != VK_ATTACHMENT_LOAD_OP_NONE)
			attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;

	device_impl->_dispatch_table.CmdBeginRendering(cmd_list, &cmd_impl->rendering.info);

	cmd_impl->_is_in_render_pass = 3;
	cmd_impl->rendering.interrupted = false;
}
#endif
