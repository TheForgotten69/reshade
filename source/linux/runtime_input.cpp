#include "input.hpp"
#include "runtime.hpp"
#if RESHADE_GUI
#include <imgui_internal.h>
#endif

std::unique_lock<std::recursive_mutex> reshade::runtime::lock_input()
{
	return _input != nullptr ? _input->lock() : std::unique_lock<std::recursive_mutex>(_input_mutex);
}

void reshade::runtime::next_input_frame()
{
	_max_mouse_position[0] = _max_mouse_position[1] = 0;

	if (_input == nullptr)
		return;

	const std::unique_lock<std::recursive_mutex> lock = _input->lock();

	// Only one of the effect runtimes that share a window can advance its input
	if (_primary_input_handler || (_primary_input_handler = _input->try_acquire_primary_handler()))
		_input->next_frame();

	for (unsigned int i = 1; i < std::size(_keys); ++i)
	{
		const bool was_down = (_last_keys[i] & 0x80) != 0;
		// A key may have been pressed and released again since the last frame, in which case it is reported as down for this one
		if (_input->is_key_down(i) || _input->is_key_pressed(i))
			_keys[i] = was_down ? 0x80 : 0x88;
		else
			_keys[i] = was_down ? 0x08 : 0x00;
	}

	// A modifier may have been released again before the end of the frame in which a shortcut was pressed, so report it as down for this one too
	for (unsigned int i = 1; i < std::size(_keys); ++i)
	{
		if (!is_key_pressed(i))
			continue;

		const uint8_t modifiers = _input->modifiers_at_press(i);
		for (const auto &[modifier, key] : { std::pair { input::modifier_ctrl, input::key_ctrl }, { input::modifier_shift, input::key_shift }, { input::modifier_alt, input::key_alt } })
			if ((modifiers & modifier) != 0)
				_keys[key] |= 0x80;
	}

	_text_input = _input->text_input();
	_mouse_wheel_delta = _input->mouse_wheel_delta();
	_mouse_position[0] = _input->mouse_position_x();
	_mouse_position[1] = _input->mouse_position_y();
	if (_input->is_mouse_position_valid())
		_input->max_mouse_position(_max_mouse_position);
}

void reshade::runtime::block_mouse_input(bool enable)
{
	_block_mouse = enable; // Mouse input is blocked by the pointer capture instead (see 'update_pointer_capture')
}
void reshade::runtime::block_keyboard_input(bool enable)
{
	_block_keyboard = enable;
	if (_primary_input_handler)
		_input->block_keyboard_input(enable);
}
void reshade::runtime::block_mouse_cursor_warping(bool enable)
{
	_block_cursor_warping = enable;
	if (_primary_input_handler)
		_input->block_mouse_cursor_warping(enable);
}

#if RESHADE_GUI
bool reshade::runtime::update_gamepad_input()
{
	return false;
}

void reshade::runtime::init_gui_input()
{
	// The cursor is drawn by the overlay or set through the input backend instead
	_imgui_context->IO.BackendFlags &= ~ImGuiBackendFlags_HasMouseCursors;

	// The input instance changes with the swap chain, so cannot pass it on directly
	ImGuiPlatformIO &platform_io = _imgui_context->PlatformIO;
	platform_io.Platform_ClipboardUserData = &_input;
	platform_io.Platform_GetClipboardTextFn = [](ImGuiContext *ctx) { return input::get_clipboard_text(static_cast<std::shared_ptr<input> *>(ctx->PlatformIO.Platform_ClipboardUserData)->get()); };
	platform_io.Platform_SetClipboardTextFn = [](ImGuiContext *ctx, const char *text) { input::set_clipboard_text(static_cast<std::shared_ptr<input> *>(ctx->PlatformIO.Platform_ClipboardUserData)->get(), text); };
}
void reshade::runtime::update_pointer_capture(bool block, bool entire_window)
{
	if (!_primary_input_handler)
		return;

	std::vector<input::capture_rect> capture;
	if (block && entire_window)
		capture.push_back({ 0.0f, 0.0f, 1.0f, 1.0f });
	else if (block)
		for (const ImGuiWindow *const window : _imgui_context->Windows)
			if (window->Active && !window->Hidden && (window->Flags & ImGuiWindowFlags_NoMouseInputs) == 0)
				capture.push_back({ window->Pos.x / _width, window->Pos.y / _height, window->Size.x / _width, window->Size.y / _height });
	_input->set_pointer_capture(std::move(capture));
}
void reshade::runtime::update_overlay_cursor()
{
	static_assert(ImGuiMouseCursor_COUNT == 11, "Update 'wayland_cursor_shape' for the new cursors");

	if (_primary_input_handler)
		_input->set_overlay_cursor(_imgui_context->IO.MouseDrawCursor ? ImGuiMouseCursor_None : ImGui::GetMouseCursor());
}
#endif
