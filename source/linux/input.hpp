/*
 * Copyright (C) 2014 Patrick Mours
 * SPDX-License-Identifier: BSD-3-Clause
 */

#pragma once

#include "reshade_api_wsi.hpp"
#include <atomic>
#include <cstdint>
#include <string>
#include <memory>
#include <mutex>
#include <vector>

namespace reshade
{
	class input_backend;

	class input
	{
	public:
		enum key
		{
			key_button_left = 0x01, // VK_LBUTTON
			key_button_right = 0x02, // VK_RBUTTON
			key_button_middle = 0x04, // VK_MBUTTON
			key_button_xbutton1 = 0x05, // VK_XBUTTON1
			key_button_xbutton2 = 0x06, // VK_XBUTTON2

			key_ctrl = 0x11, // VK_CONTROL
			key_left_ctrl = 0xA2, // VK_LCONTROL
			key_right_ctrl = 0xA3, // VK_RCONTROL
			key_shift = 0x10, // VK_SHIFT
			key_left_shift = 0xA0, // VK_LSHIFT
			key_right_shift = 0xA1, // VK_RSHIFT
			key_alt = 0x12, // VK_MENU
			key_left_alt = 0xA4, // VK_LMENU
			key_right_alt = 0xA5, // VK_RMENU
			key_left_windows = 0x5B, // VK_LWIN
			key_right_windows = 0x5C, // VK_RWIN

			key_space = 0x20, // VK_SPACE
			key_backspace = 0x08, // VK_BACK
			key_tab = 0x09, // VK_TAB
			key_return = 0x0D, // VK_RETURN
			key_escape = 0x1B, // VK_ESCAPE
			key_left = 0x25, // VK_LEFT
			key_right = 0x27, // VK_RIGHT
			key_up = 0x26, // VK_UP
			key_down = 0x28, // VK_DOWN
			key_page_up = 0x21, // VK_PRIOR
			key_page_down = 0x22, // VK_NEXT
			key_end = 0x23, // VK_END
			key_home = 0x24, // VK_HOME
			key_insert = 0x2D, // VK_INSERT
			key_delete = 0x2E, // VK_DELETE
			key_application = 0x5D, // VK_APPS

			key_comma = 0xBC, // VK_OEM_COMMA
			key_minus = 0xBD, // VK_OEM_MINUS
			key_period = 0xBE, // VK_OEM_PERIOD
			key_slash = 0xBF, // VK_OEM_2
			key_semicolon = 0xBA, // VK_OEM_1
			key_plus = 0xBB, // VK_OEM_PLUS
			key_left_bracket = 0xDB, // VK_OEM_4
			key_backslash = 0xDC, // VK_OEM_5
			key_right_bracket = 0xDD, // VK_OEM_6
			key_apostrophe = 0xDE, // VK_OEM_7
			key_grave_accent = 0xC0, // VK_OEM_3

			key_f1 = 0x70, // VK_F1
			key_f2 = 0x71, // VK_F2
			key_f3 = 0x72, // VK_F3
			key_f4 = 0x73, // VK_F4
			key_f5 = 0x74, // VK_F5
			key_f6 = 0x75, // VK_F6
			key_f7 = 0x76, // VK_F7
			key_f8 = 0x77, // VK_F8
			key_f9 = 0x78, // VK_F9
			key_f10 = 0x79, // VK_F10
			key_f11 = 0x7A, // VK_F11
			key_f12 = 0x7B, // VK_F12

		};
		/// <summary>
		/// A window handle (HWND).
		/// </summary>
		using window_handle = void *;

		explicit input(window_handle window);
		~input();

		/// <summary>
		/// Gets the input manager for the specified window.
		/// </summary>
		/// <param name="window">Window handle of the target window.</param>
		/// <returns>Pointer to the input manager registered for this <paramref name="window"/>.</returns>
		static std::shared_ptr<input> register_window(window_handle window);
		bool try_acquire_primary_handler();
		void release_primary_handler();
		using wsi_kind = api::wsi::surface_kind;
		static void register_surface(window_handle window, wsi_kind kind, void *display, uintptr_t vulkan_surface, unsigned int width, unsigned int height);
		static void unregister_surface(window_handle window, uintptr_t vulkan_surface);

		static const char *get_clipboard_text(void *user_data);
		static void set_clipboard_text(void *user_data, const char *text);

		// Before accessing input data with any of the member functions below, first call "lock()" and keep the returned object alive while accessing it.

		bool is_key_down(unsigned int keycode) const { return (_keys[keycode] & key_held) != 0; }
		bool is_key_pressed(unsigned int keycode) const { return (_keys[keycode] & key_pressed_in_frame) != 0; }
		bool is_key_released(unsigned int keycode) const { return (_keys[keycode] & key_released_in_frame) != 0; }
		bool is_any_key_down() const;

		enum modifier : uint8_t { modifier_ctrl = 1, modifier_shift = 2, modifier_alt = 4 };
		/// <summary>
		/// Gets the modifiers that were held when the specified <paramref name="keycode"/> was last pressed. They may have been released again since, even if that happened in the same frame.
		/// </summary>
		uint8_t modifiers_at_press(unsigned int keycode) const { return _key_press_modifiers[keycode]; }

		short mouse_wheel_delta() const { return _mouse_wheel_delta; }
		unsigned int mouse_position_x() const { return _mouse_position[0]; }
		unsigned int mouse_position_y() const { return _mouse_position[1]; }
		void max_mouse_position(unsigned int position[2]) const;

		/// <summary>
		/// Gets the text that was entered during the current frame, in UTF-16.
		/// </summary>
		const std::wstring &text_input() const { return _text_input; }

		/// <summary>
		/// Set to <see langword="true"/> to prevent keyboard input from reaching the application.
		/// </summary>
		void block_keyboard_input(bool enable) { _block_keyboard = enable; }
		bool is_blocking_keyboard_input() const { return _block_keyboard; }
		/// <summary>
		/// Set to <see langword="true"/> to prevent the application from moving or confining the cursor.
		/// </summary>
		void block_mouse_cursor_warping(bool enable);
		bool is_mouse_position_valid() const;
		bool needs_overlay_cursor() const;
		void set_overlay_cursor(int cursor);

		struct capture_rect { float x, y, width, height; };
		void set_pointer_capture(std::vector<capture_rect> regions) { _pointer_capture = std::move(regions); }
		struct key_transition { unsigned int key; bool down; };
		const std::vector<key_transition> &key_transitions() const { return _key_transitions; }

		/// <summary>
		/// Locks access to the input data so it cannot be modified in another thread.
		/// </summary>
		/// <returns>RAII object holding the lock, which releases it after going out of scope.</returns>
		auto lock() { return std::unique_lock<std::recursive_mutex>(_mutex); }

		/// <summary>
		/// Notifies the input manager to advance a frame.
		/// This updates input state to e.g. track whether a key was pressed this frame or before.
		/// </summary>
		void next_frame();

	private:
		std::recursive_mutex _mutex;
		window_handle _window;
		bool _block_keyboard = false;
		std::atomic_bool _primary_handler_claimed = false;
		uint8_t _keys[256] = {};
		short _mouse_wheel_delta = 0;
		unsigned int _mouse_position[2] = {};
		uint64_t _frame_count = 0; // Keep track of frame count to identify windows with a lot of rendering
		std::wstring _text_input;
		static constexpr uint8_t key_held = 0x80;
		static constexpr uint8_t key_pressed_in_frame = 0x10;
		static constexpr uint8_t key_released_in_frame = 0x20;

		uint8_t _key_press_modifiers[256] = {};
		std::vector<key_transition> _key_transitions;
		std::vector<capture_rect> _pointer_capture;
		input_backend *_backend = nullptr;

		friend class input_backend;
	};
}
