#pragma once

#include "paths.hpp"
#include <dlfcn.h>

// Stand-ins for the Win32 functions used to load add-ons
using HMODULE = void *;

inline void *GetProcAddress(HMODULE module, const char *name)
{
	return dlsym(module, name);
}
template <typename T>
inline T InterlockedIncrement(T *value)
{
	return __atomic_add_fetch(value, 1, __ATOMIC_ACQ_REL);
}
template <typename T>
inline T InterlockedDecrement(T *value)
{
	return __atomic_sub_fetch(value, 1, __ATOMIC_ACQ_REL);
}
/// <summary>
/// Also unregisters the add-on, which Windows add-ons do themselves in 'DllMain'.
/// </summary>
bool FreeLibrary(HMODULE module);

HMODULE get_module_handle(const void *address);

bool is_windows_module(const std::filesystem::path &path);

namespace reshade
{
	std::filesystem::path get_default_addon_search_path();
	std::filesystem::path get_installed_addon_path();
}
