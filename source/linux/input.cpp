/*
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "runtime.hpp"

void reshade::runtime::next_input_frame()
{
}

void reshade::runtime::block_mouse_input(bool enable)
{
	_block_mouse = enable;
}
void reshade::runtime::block_keyboard_input(bool enable)
{
	_block_keyboard = enable;
}
void reshade::runtime::block_mouse_cursor_warping(bool enable)
{
	_block_cursor_warping = enable;
}

#if RESHADE_GUI
bool reshade::runtime::update_gamepad_input()
{
	return false;
}
#endif
