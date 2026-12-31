/*
 * SPDX-License-Identifier: BSD-3-Clause OR MIT
 */

#include "vulkan_impl_device.hpp"
#include "vulkan_impl_command_queue.hpp"
#include "vulkan_impl_swapchain.hpp"
#include "vulkan_impl_type_convert.hpp"
#include "vulkan_swapchain_override.hpp"
#include "dll_log.hpp"

#define vk device->_dispatch_table

bool reshade::vulkan::validate_swapchain_override(device_impl *device, const VkSwapchainCreateInfoKHR &application_create_info, VkSwapchainCreateInfoKHR &create_info)
{
	if (create_info.imageFormat == application_create_info.imageFormat && create_info.imageColorSpace == application_create_info.imageColorSpace)
		return false;

	uint32_t num_formats = 0;
	vk.GetPhysicalDeviceSurfaceFormatsKHR(device->_physical_device, create_info.surface, &num_formats, nullptr);
	std::vector<VkSurfaceFormatKHR> formats(num_formats);
	if (num_formats == 0 || vk.GetPhysicalDeviceSurfaceFormatsKHR(device->_physical_device, create_info.surface, &num_formats, formats.data()) < VK_SUCCESS)
		num_formats = 0;

	const bool supported = surface_format_supported(formats.data(), num_formats, create_info.imageFormat, create_info.imageColorSpace);
	if (supported && (create_info.imageFormat == application_create_info.imageFormat || proxy_blit_decodes_srgb(convert_format(application_create_info.imageFormat))))
	{
		log::message(log::level::info, "Applying add-on swap chain override: format %d, color space %d.", static_cast<int>(create_info.imageFormat), static_cast<int>(create_info.imageColorSpace));
		return true;
	}

	log::message(log::level::warning, "Add-on swap chain override (format %d, color space %d) %s; reverting to the application's (format %d, color space %d).",
		static_cast<int>(create_info.imageFormat), static_cast<int>(create_info.imageColorSpace),
		supported ? "cannot be fed from the application's format" : "is not supported by the surface",
		static_cast<int>(application_create_info.imageFormat), static_cast<int>(application_create_info.imageColorSpace));

	create_info.imageFormat = application_create_info.imageFormat;
	create_info.imageColorSpace = application_create_info.imageColorSpace;
	return false;
}

void reshade::vulkan::create_proxy_images(device_impl *device, object_data<VK_OBJECT_TYPE_SWAPCHAIN_KHR> *swapchain, const VkSwapchainCreateInfoKHR &application_create_info)
{
	log::message(log::level::info, "Using Vulkan proxy swapchain images to preserve the application's render format.");

	assert(application_create_info.imageArrayLayers <= std::numeric_limits<uint16_t>::max());
	api::resource_desc proxy_desc(
		application_create_info.imageExtent.width,
		application_create_info.imageExtent.height,
		static_cast<uint16_t>(application_create_info.imageArrayLayers), 1,
		convert_format(application_create_info.imageFormat), 1,
		api::memory_heap::default_,
		api::resource_usage::undefined);
	convert_image_usage_flags_to_usage(application_create_info.imageUsage | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, proxy_desc.usage);
	proxy_desc.usage |= api::resource_usage::copy_source;

	api::resource_desc srgb_desc = proxy_desc;
	srgb_desc.texture.format = api::format_to_default_typed(proxy_desc.texture.format, 1);
	srgb_desc.usage = api::resource_usage::copy_source | api::resource_usage::copy_dest;

	swapchain->_proxy_images.resize(swapchain->_back_buffers.size());

	bool success = device->create_resource(srgb_desc, nullptr, api::resource_usage::undefined, &swapchain->_proxy_srgb_image);
	for (api::resource &image : swapchain->_proxy_images)
		success = success && device->create_resource(proxy_desc, nullptr, api::resource_usage::undefined, &image);

	if (!success)
	{
		log::message(log::level::error, "Failed to create a Vulkan proxy swapchain image.");
		destroy_proxy_images(device, swapchain);
	}
}
void reshade::vulkan::destroy_proxy_images(device_impl *device, object_data<VK_OBJECT_TYPE_SWAPCHAIN_KHR> *swapchain)
{
	for (const api::resource image : swapchain->_proxy_images)
		device->destroy_resource(image);
	swapchain->_proxy_images.clear();

	device->destroy_resource(swapchain->_proxy_srgb_image);
	swapchain->_proxy_srgb_image = {};
	swapchain->_proxy_srgb_image_initialized = false;
}
void reshade::vulkan::copy_proxy_image(device_impl *device, object_data<VK_OBJECT_TYPE_SWAPCHAIN_KHR> *swapchain)
{
	const uint32_t image_index = swapchain->_swap_index;
	api::command_list *const cmd_list = device->_primary_graphics_queue != nullptr ? device->_primary_graphics_queue->get_immediate_command_list() : nullptr;
	if (image_index >= swapchain->_proxy_images.size() || cmd_list == nullptr)
	{
		log::message(log::level::error, "Cannot copy a Vulkan proxy swapchain image for presentation.");
		return;
	}

	const api::resource source = swapchain->_proxy_images[image_index];
	const api::resource srgb_source = swapchain->_proxy_srgb_image;
	const api::resource destination = swapchain->get_back_buffer(image_index);

	// The intermediate image is shared between frames, so this has to wait for the copy of the previous frame to finish
	cmd_list->barrier(srgb_source, swapchain->_proxy_srgb_image_initialized ? api::resource_usage::copy_source : api::resource_usage::undefined, api::resource_usage::copy_dest);
	swapchain->_proxy_srgb_image_initialized = true;

	cmd_list->barrier(source, api::resource_usage::present, api::resource_usage::copy_source);
	cmd_list->copy_texture_region(source, 0, nullptr, srgb_source, 0, nullptr, api::filter_mode::min_mag_mip_point);
	cmd_list->barrier(source, api::resource_usage::copy_source, api::resource_usage::present);

	// The full-extent blit overwrites the image, so its previous contents and layout are irrelevant
	const api::subresource_box destination_box = { 0, 0, 0, swapchain->_create_info.imageExtent.width, swapchain->_create_info.imageExtent.height, 1 };
	cmd_list->barrier(destination, api::resource_usage::undefined, api::resource_usage::copy_dest);
	cmd_list->barrier(srgb_source, api::resource_usage::copy_dest, api::resource_usage::copy_source);
	cmd_list->copy_texture_region(srgb_source, 0, nullptr, destination, 0, &destination_box, api::filter_mode::min_mag_mip_linear);
	cmd_list->barrier(destination, api::resource_usage::copy_dest, api::resource_usage::present);
}
