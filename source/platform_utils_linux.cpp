/*
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "platform_utils.hpp"
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

// The script has to put its command into the background, so that the shell exits immediately and the command does not become a zombie of the application
static bool run_script(const char *script, const char *argument, const std::filesystem::path &working_directory = {})
{
	posix_spawn_file_actions_t actions;
	posix_spawn_file_actions_init(&actions);
	if (!working_directory.empty())
		posix_spawn_file_actions_addchdir_np(&actions, working_directory.c_str());

	const char *const args[] = { "sh", "-c", script, "sh", argument, nullptr };
	pid_t pid;
	const int error = posix_spawn(&pid, "/bin/sh", &actions, nullptr, const_cast<char *const *>(args), environ);
	posix_spawn_file_actions_destroy(&actions);
	if (error != 0)
		return false;

	waitpid(pid, nullptr, 0);
	return true;
}

bool reshade::utils::open_explorer(const std::filesystem::path &path)
{
	return run_script("xdg-open \"$1\" >/dev/null 2>&1 &", path.parent_path().c_str());
}

bool reshade::utils::execute_command(const std::string &command_line, const std::filesystem::path &working_directory, bool)
{
	// Check if this is actually a website URL that should be opened in the default web browser
	if (command_line.compare(0, 4, "http") == 0 && command_line.find_first_of(" \t") == std::string::npos)
		return run_script("xdg-open \"$1\" >/dev/null 2>&1 &", command_line.c_str());

	return run_script("eval \"$1\" >/dev/null 2>&1 &", command_line.c_str(), working_directory);
}

void reshade::utils::play_sound_async(const std::filesystem::path &audio_file)
{
	run_script("(pw-play \"$1\" || paplay \"$1\" || aplay \"$1\") >/dev/null 2>&1 &", audio_file.c_str());
}

bool reshade::utils::is_keyboard_layout_german()
{
	return false;
}
