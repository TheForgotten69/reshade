/*
 * Copyright (C) 2022 Patrick Mours
 * SPDX-License-Identifier: BSD-3-Clause
 */

#pragma once

#include <filesystem>

#ifndef _WIN32
#include <cstdio>
#include <ctime>
#include <string>

#define SH_DENYNO 0
#define SH_DENYWR 0

inline FILE *_wfsopen(const char *path, const wchar_t *mode, int)
{
	return fopen(path, std::string(mode, mode + std::char_traits<wchar_t>::length(mode)).c_str());
}

#define localtime_s(tm, time) localtime_r(time, tm)
#endif

namespace reshade::utils
{
	/// <summary>
	/// Opens a file explorer window with the specified file selected.
	/// </summary>
	bool open_explorer(const std::filesystem::path &path);

	/// <summary>
	/// Executes the specified command as a new process, with basic (not elevated) user privileges.
	/// </summary>
	bool execute_command(const std::string &command_line, const std::filesystem::path &working_directory = std::filesystem::path(), bool hide_window = false);

	/// <summary>
	/// Plays the specified audio file asynchronously.
	/// </summary>
	void play_sound_async(const std::filesystem::path &audio_file);

#ifdef __linux__
	/// <summary>
	/// Gets the path to a system font that supports the characters of the specified language, or an empty path if the default font does.
	/// </summary>
	std::filesystem::path find_language_font(const std::string &language);
#endif

	/// <summary>
	/// Checks whether the current keyboard layout is German.
	/// </summary>
	bool is_keyboard_layout_german();
}
