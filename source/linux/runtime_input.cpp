#include "input.hpp"
#include "runtime.hpp"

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

	_text_input = _input->text_input();
	_mouse_wheel_delta = _input->mouse_wheel_delta();
	_mouse_position[0] = _input->mouse_position_x();
	_mouse_position[1] = _input->mouse_position_y();
	if (_input->is_mouse_position_valid())
		_input->max_mouse_position(_max_mouse_position);
}

void reshade::runtime::block_mouse_input(bool enable)
{
	_block_mouse = enable;
	if (_primary_input_handler)
		_input->block_mouse_input(enable);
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
#endif
