#include "addon_loader.hpp"
#include "reshade.hpp"
#include <array>
#include <fstream>
#include <link.h>

extern std::filesystem::path g_reshade_dll_path;

HMODULE g_module_handle = get_module_handle(reinterpret_cast<const void *>(&get_module_handle));

HMODULE get_module_handle(const void *address)
{
	dl_find_object result;
	return _dl_find_object(const_cast<void *>(address), &result) == 0 ? result.dlfo_link_map : nullptr;
}
std::filesystem::path get_module_path(HMODULE module)
{
	if (module == g_module_handle)
		return g_reshade_dll_path;

	link_map *map = nullptr;
	return dlinfo(module, RTLD_DI_LINKMAP, &map) == 0 ? std::filesystem::u8path(map->l_name) : std::filesystem::path();
}

bool FreeLibrary(HMODULE module)
{
	ReShadeUnregisterAddon(module);
	return dlclose(module) == 0;
}

bool is_windows_module(const std::filesystem::path &path)
{
	std::ifstream file(path, std::ios::binary);
	std::array<unsigned char, 64> dos_header = {};
	if (!file.read(reinterpret_cast<char *>(dos_header.data()), dos_header.size()) || dos_header[0] != 'M' || dos_header[1] != 'Z')
		return false;

	const uint32_t pe_offset =
		static_cast<uint32_t>(dos_header[0x3c]) |
		(static_cast<uint32_t>(dos_header[0x3d]) << 8) |
		(static_cast<uint32_t>(dos_header[0x3e]) << 16) |
		(static_cast<uint32_t>(dos_header[0x3f]) << 24);
	std::array<char, 4> signature = {};
	file.seekg(pe_offset);
	return file.read(signature.data(), signature.size()) && signature == std::array<char, 4> { 'P', 'E', '\0', '\0' };
}

std::filesystem::path reshade::get_default_addon_search_path()
{
	return utils::xdg_path("XDG_DATA_HOME", ".local/share") / "reshade";
}
std::filesystem::path reshade::get_installed_addon_path()
{
	return (g_reshade_dll_path.parent_path() / RESHADE_ADDON_INSTALL_RELATIVE_PATH).lexically_normal();
}
