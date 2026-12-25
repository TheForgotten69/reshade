/*
 * SPDX-License-Identifier: BSD-3-Clause OR MIT
 */

#pragma once

#include <algorithm>
#include <glad/vulkan.h>

namespace reshade::vulkan
{
	/// <summary>
	/// Graphics state the application set on a command buffer, so that it can be restored after an add-on recorded its own commands.
	/// </summary>
	struct application_state
	{
		enum : uint32_t
		{
			viewport = 1 << 0,
			scissor = 1 << 1,
			depth_bias = 1 << 2,
			depth_bias_enable = 1 << 3,
			cull_mode = 1 << 4,
			front_face = 1 << 5,
			depth_bounds = 1 << 6,
			depth_bounds_test = 1 << 7,
			depth_test = 1 << 8,
			depth_write = 1 << 9,
			depth_compare = 1 << 10,
			stencil_test = 1 << 11,
			stencil_op = 1 << 12,
			stencil_compare_mask = 1 << 13,
			stencil_write_mask = 1 << 14,
			stencil_reference = 1 << 15,
		};

		struct vertex_buffer
		{
			VkBuffer buffer;
			VkDeviceSize offset, size, stride;
		};
		struct stencil_face
		{
			VkStencilOp fail, pass, depth_fail;
			VkCompareOp compare;
			uint32_t compare_mask, write_mask, reference;
		};

		bool recorded = false;
		uint32_t set_mask = 0;

		VkPipeline graphics_pipeline = VK_NULL_HANDLE;

		vertex_buffer vertex_buffers[16] = {};
		uint32_t vertex_buffer_mask = 0;
		bool vertex_buffer_strides = false;

		VkViewport viewports[8] = {};
		VkRect2D scissors[8] = {};
		uint32_t viewport_count = 0, scissor_count = 0;
		bool viewports_with_count = false, scissors_with_count = false;

		float depth_bias_values[3] = {}, depth_bounds_values[2] = {};
		VkBool32 depth_bias_enabled = VK_FALSE, depth_bounds_tested = VK_FALSE, depth_tested = VK_FALSE, depth_written = VK_FALSE, stencil_tested = VK_FALSE;
		VkCullModeFlags cull = VK_CULL_MODE_NONE;
		VkFrontFace front = VK_FRONT_FACE_COUNTER_CLOCKWISE;
		VkCompareOp depth_compare_op = VK_COMPARE_OP_ALWAYS;
		stencil_face stencil[2] = {};

		template <typename T>
		void set(uint32_t flag, T &member, T value)
		{
			member = value;
			set_mask |= flag;
		}

		void set_graphics_pipeline(VkPipelineBindPoint bind_point, VkPipeline pipeline)
		{
			if (bind_point == VK_PIPELINE_BIND_POINT_GRAPHICS)
				graphics_pipeline = pipeline;
		}
		void set_vertex_buffers(uint32_t first, uint32_t count, const VkBuffer *buffers, const VkDeviceSize *offsets, const VkDeviceSize *sizes, const VkDeviceSize *strides)
		{
			for (uint32_t i = 0; i < count && first + i < std::size(vertex_buffers); ++i)
			{
				vertex_buffers[first + i] = { buffers[i], offsets[i], sizes != nullptr ? sizes[i] : VK_WHOLE_SIZE, strides != nullptr ? strides[i] : 0 };
				vertex_buffer_mask |= 1u << (first + i);
			}
			vertex_buffer_strides |= strides != nullptr;
		}
		void set_viewports(uint32_t first, uint32_t count, const VkViewport *data, bool with_count)
		{
			if (first != 0 || count > std::size(viewports))
				return;
			std::copy_n(data, count, viewports);
			viewport_count = count;
			set(viewport, viewports_with_count, with_count);
		}
		void set_scissors(uint32_t first, uint32_t count, const VkRect2D *data, bool with_count)
		{
			if (first != 0 || count > std::size(scissors))
				return;
			std::copy_n(data, count, scissors);
			scissor_count = count;
			set(scissor, scissors_with_count, with_count);
		}
		void set_depth_bias(float constant_factor, float clamp, float slope_factor)
		{
			depth_bias_values[0] = constant_factor;
			depth_bias_values[1] = clamp;
			depth_bias_values[2] = slope_factor;
			set_mask |= depth_bias;
		}
		void set_depth_bounds(float min, float max)
		{
			depth_bounds_values[0] = min;
			depth_bounds_values[1] = max;
			set_mask |= depth_bounds;
		}
		void set_stencil(uint32_t flag, VkStencilFaceFlags face_mask, uint32_t stencil_face::*member, uint32_t value)
		{
			for (uint32_t i = 0; i < 2; ++i)
				if ((face_mask & (1u << i)) != 0)
					stencil[i].*member = value;
			set_mask |= flag;
		}
		void set_stencil_op(VkStencilFaceFlags face_mask, VkStencilOp fail, VkStencilOp pass, VkStencilOp depth_fail, VkCompareOp compare)
		{
			for (stencil_face *const face : { &stencil[0], &stencil[1] })
				if ((face_mask & (1u << (face - stencil))) != 0)
					face->fail = fail, face->pass = pass, face->depth_fail = depth_fail, face->compare = compare;
			set_mask |= stencil_op;
		}

		void restore(const GladVulkanContext &vk, VkCommandBuffer cmd_list) const;
	};

	/// <summary>
	/// Copy of the dynamic rendering instance the application began on a command buffer, so that an add-on can interrupt and resume it.
	/// </summary>
	struct application_rendering
	{
		// VkRenderingAttachmentFlagsInfoKHR
		struct attachment_flags_info
		{
			VkStructureType sType;
			const void *pNext;
			VkFlags flags;
		};

		VkRenderingInfo info = {};
		VkRenderingAttachmentInfo attachments[8 + 2] = {};
		attachment_flags_info attachment_flags[8 + 2] = {};
		bool interrupted = false;

		void record(const VkRenderingInfo &rendering_info);
	};
}
