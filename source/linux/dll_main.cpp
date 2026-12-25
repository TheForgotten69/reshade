/*
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "version.h"
#include "dll_log.hpp"
#include "ini_file.hpp"
#include "runtime.hpp"
#include "effect_parser.hpp"
#include "game_identity.hpp"
#include <cstdlib>
#include <fstream>
#include <dlfcn.h>
#include <unistd.h>

std::filesystem::path g_reshade_dll_path;
std::filesystem::path g_reshade_base_path;
std::filesystem::path g_target_executable_path;

static std::string get_environment(const char *name)
{
	const char *const value = std::getenv(name);
	return value != nullptr ? value : std::string();
}

static std::filesystem::path get_xdg_path(const char *name, const char *default_path)
{
	const std::filesystem::path path = get_environment(name);
	return path.is_absolute() ? path : std::filesystem::path(get_environment("HOME")) / default_path;
}

static bool create_default_config(const std::filesystem::path &path, const std::filesystem::path &data_path)
{
	std::error_code ec;
	const std::filesystem::path cache_path = get_xdg_path("XDG_CACHE_HOME", ".cache") / "reshade";
	std::filesystem::create_directories(cache_path, ec);
	std::filesystem::create_directories(path.parent_path(), ec);

	// Processes of the same game (e.g. launched through Wine) can get here simultaneously, so write to a temporary file first
	const std::filesystem::path temp_path = path.native() + '.' + std::to_string(getpid());
	reshade::ini_file config(temp_path);
	config.set("GENERAL", "EffectSearchPaths", data_path / "reshade-shaders" / "Shaders" / "**");
	config.set("GENERAL", "TextureSearchPaths", data_path / "reshade-shaders" / "Textures" / "**");
	config.set("GENERAL", "IntermediateCachePath", cache_path);
	config.set("SCREENSHOT", "SavePath", std::filesystem::path("."));
	if (!config.save())
		return false;

	std::filesystem::rename(temp_path, path, ec);
	return !ec;
}

static bool initialize()
{
	std::error_code ec;

	if (Dl_info info; dladdr(&g_reshade_dll_path, &info) != 0)
		g_reshade_dll_path = std::filesystem::canonical(info.dli_fname, ec);

	const std::string appimage_path = get_environment("APPIMAGE");
	g_target_executable_path = std::filesystem::canonical(appimage_path.empty() ? "/proc/self/exe" : appimage_path, ec);

	std::vector<std::string> command_line;
	std::ifstream command_line_stream("/proc/self/cmdline", std::ios::binary);
	for (std::string argument; std::getline(command_line_stream, argument, '\0');)
		command_line.push_back(std::move(argument));

	const std::filesystem::path data_home = get_xdg_path("XDG_DATA_HOME", ".local/share");
	const reshade::process::game_identity identity = reshade::process::resolve_game_identity({
		g_target_executable_path,
		std::string(),
		command_line,
		get_environment("SteamAppId"),
		get_environment("STEAM_COMPAT_INSTALL_PATH"),
		get_environment("WINEPREFIX"),
		get_environment("RESHADE_PROFILE") });

	// Use the configuration file next to the executable if there is one, same as on Windows
	std::filesystem::path config_path = g_target_executable_path.parent_path() / "ReShade.ini";
	if (identity.wine_host || !std::filesystem::exists(config_path, ec))
	{
		config_path = identity.configuration_path(data_home);
		if (!std::filesystem::exists(config_path, ec))
			create_default_config(config_path, data_home / "reshade");
	}
	g_reshade_base_path = config_path.parent_path();

	const reshade::ini_file config(config_path);
	if (config.get("INSTALL", "Logging") || (!config.has("INSTALL", "Logging") && std::getenv("RESHADE_DISABLE_LOGGING") == nullptr))
	{
		const std::filesystem::path log_path = identity.log_path(data_home);
		std::filesystem::create_directories(log_path.parent_path(), ec);
		reshade::log::open_log_file(log_path, ec);
	}

	reshade::log::message(reshade::log::level::info,
		"Initializing crosire's ReShade version '" VERSION_STRING_FILE "' loaded from '%s' into '%s' using '%s' ...",
		g_reshade_dll_path.c_str(), g_target_executable_path.c_str(), config_path.c_str());
	return true;
}

// Has to come after the paths above, since those have to be constructed first
[[maybe_unused]] static const bool s_initialized = initialize();

// The parts of the runtime below only exist on Windows
void reshadefx::parser::set_codegen_dxbc(unsigned int, bool, int)
{
}

#if RESHADE_GUI
bool reshade::runtime::init_gui_vr()
{
	return false;
}
void reshade::runtime::deinit_gui_vr()
{
}
void reshade::runtime::draw_gui_vr()
{
}
#endif
