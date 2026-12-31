#include "platform_utils.hpp"
#include "dll_log.hpp"
#include <cerrno>
#include <fontconfig/fontconfig.h>
#include <spawn.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <thread>
#include <vector>

extern char **environ;

namespace
{
	bool spawn_detached(const std::vector<const char *> &argv, const std::filesystem::path &working_directory, bool hide_window)
	{
		posix_spawn_file_actions_t file_actions;
		if (posix_spawn_file_actions_init(&file_actions) != 0)
			return false;

		bool ok = true;
		if (!working_directory.empty())
			ok = posix_spawn_file_actions_addchdir_np(&file_actions, working_directory.c_str()) == 0;
		if (ok && hide_window)
		{
			ok =
				posix_spawn_file_actions_addopen(&file_actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0) == 0 &&
				posix_spawn_file_actions_addopen(&file_actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0) == 0 &&
				posix_spawn_file_actions_addopen(&file_actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0;
		}

		pid_t child = -1;
		if (ok)
			ok = posix_spawnp(&child, argv[0], &file_actions, nullptr, const_cast<char *const *>(argv.data()), environ) == 0;

		posix_spawn_file_actions_destroy(&file_actions);
		if (!ok)
			return false;

		try
		{
			std::thread([child]() {
				int status = 0;
				while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
			}).detach();
		}
		catch (...)
		{
		}
		return true;
	}
}

static std::filesystem::path find_system_font(const char *family)
{
	std::filesystem::path result;
	FcPattern *const pattern = FcNameParse(reinterpret_cast<const FcChar8 *>(family));
	if (pattern == nullptr)
		return result;

	FcConfigSubstitute(nullptr, pattern, FcMatchPattern);
	FcDefaultSubstitute(pattern);

	FcResult match_result = FcResultNoMatch;
	if (FcPattern *const match = FcFontMatch(nullptr, pattern, &match_result))
	{
		FcChar8 *file = nullptr;
		if (FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch && file != nullptr)
			result = std::filesystem::u8path(reinterpret_cast<const char *>(file));
		FcPatternDestroy(match);
	}

	FcPatternDestroy(pattern);
	return result;
}

std::filesystem::path reshade::utils::find_language_font(const std::string &language)
{
	const std::string code = language.substr(0, 2);
	if (code == "zh")
	{
		const bool traditional = language.find("HK") != std::string::npos || language.find("TW") != std::string::npos || language.find("Hant") != std::string::npos;
		return find_system_font(traditional ? "Noto Sans CJK TC" : "Noto Sans CJK SC");
	}

	constexpr std::pair<const char *, const char *> language_fonts[] = {
		{ "ar", "Noto Sans Arabic" },
		{ "bg", "Noto Sans" },
		{ "pl", "Noto Sans" },
		{ "ru", "Noto Sans" },
		{ "sl", "Noto Sans" },
		{ "tr", "Noto Sans" },
		{ "th", "Noto Sans Thai" },
		{ "ja", "Noto Sans CJK JP" },
		{ "ko", "Noto Sans CJK KR" },
	};
	for (const auto &[language_code, family] : language_fonts)
		if (code == language_code)
			return find_system_font(family);
	return {};
}

bool reshade::utils::open_explorer(const std::filesystem::path &path)
{
	std::error_code ec;
	const std::filesystem::path directory = std::filesystem::is_directory(path, ec) ? path : path.parent_path();
	if (spawn_detached({ "xdg-open", directory.c_str(), nullptr }, {}, true))
		return true;
	log::message(log::level::warning, "Failed to launch 'xdg-open' for '%s'.", directory.c_str());
	return false;
}

bool reshade::utils::execute_command(const std::string &command_line, const std::filesystem::path &working_directory, bool hide_window)
{
	if (command_line.empty())
		return false;
	if (spawn_detached({ "/bin/sh", "-c", command_line.c_str(), nullptr }, working_directory, hide_window))
		return true;
	log::message(log::level::warning, "Failed to execute command '%s'.", command_line.c_str());
	return false;
}

void reshade::utils::play_sound_async(const std::filesystem::path &path)
{
	for (const char *const player : { "pw-play", "paplay", "aplay" })
		if (spawn_detached({ player, path.c_str(), nullptr }, {}, true))
			return;
	log::message(log::level::warning, "Failed to play '%s', none of pw-play, paplay or aplay is available.", path.c_str());
}
