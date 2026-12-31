/*
 * SPDX-License-Identifier: BSD-3-Clause OR MIT
 */

#pragma once

#include <algorithm>
#include <glad/vulkan.h>
#include "reshade_api_format.hpp"

namespace reshade::vulkan
{
	class device_impl;
	template <VkObjectType type>
	struct object_data;

	// Whether the surface lists this exact (format, color space) pair.
	inline bool surface_format_supported(const VkSurfaceFormatKHR *formats, uint32_t count, VkFormat format, VkColorSpaceKHR color_space)
	{
		return std::any_of(formats, formats + count,
			[=](const VkSurfaceFormatKHR &f) { return f.format == format && f.colorSpace == color_space; });
	}

	// The proxy sRGB blit reads the application's image through an sRGB view when one exists, which only works for formats with distinct sRGB and linear variants.
	inline bool proxy_blit_decodes_srgb(api::format app_format)
	{
		return api::format_to_default_typed(app_format, 1) != api::format_to_default_typed(app_format, 0);
	}

	/// <summary>
	/// Checks that the format and color space an add-on chose can be used with the surface, and reverts them to those requested by the application otherwise.
	/// </summary>
	/// <returns><see langword="true"/> if they still differ, in which case the application has to render to proxy images instead, <see langword="false"/> otherwise.</returns>
	bool validate_swapchain_override(device_impl *device, const VkSwapchainCreateInfoKHR &application_create_info, VkSwapchainCreateInfoKHR &create_info);

	void create_proxy_images(device_impl *device, object_data<VK_OBJECT_TYPE_SWAPCHAIN_KHR> *swapchain, const VkSwapchainCreateInfoKHR &application_create_info);
	void destroy_proxy_images(device_impl *device, object_data<VK_OBJECT_TYPE_SWAPCHAIN_KHR> *swapchain);
	/// <summary>
	/// Copies the proxy image that is about to be presented to the actual back buffer.
	/// </summary>
	void copy_proxy_image(device_impl *device, object_data<VK_OBJECT_TYPE_SWAPCHAIN_KHR> *swapchain);
}
