#include "dll_resources.hpp"
#include "effect_parser.hpp"
#include "resources_linux.hpp"
#include "runtime.hpp"
#include "state_block.hpp"
#include "version.h"

#if RESHADE_LOCALIZATION
#include "localization_linux.hpp"
#include <algorithm>
#include <cstdlib>
#endif

extern "C"
{
	const char *ReShadeVersion = VERSION_STRING_PRODUCT;
}

// DXBC is only used by D3D
void reshadefx::parser::set_codegen_dxbc(unsigned int, bool, int)
{
}

// Only D3D and OpenGL need to restore application state
void reshade::api::create_state_block(api::device *, state_block *out_state_block)
{
	*out_state_block = { 0 };
}
void reshade::api::destroy_state_block(api::device *, state_block)
{
}
void reshade::api::apply_state(api::command_list *, state_block)
{
}
void reshade::api::capture_state(api::command_list *, state_block)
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

reshade::resources::data_resource reshade::resources::load_data_resource(unsigned short id)
{
	for (const embedded_data_resource &resource : embedded_data_resources)
		if (resource.id == id)
			return { resource.size, resource.data };
	return { 0, nullptr };
}

#if RESHADE_LOCALIZATION

namespace
{
	thread_local std::string s_current_language;

	std::string detect_system_language()
	{
		for (const char *const name : { "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG" })
		{
			const char *const value = std::getenv(name);
			if (value == nullptr || *value == '\0')
				continue;

			std::string language = value;
			if (const size_t colon = language.find(':'); colon != std::string::npos)
				language.resize(colon);
			if (const size_t suffix = language.find_first_of(".@"); suffix != std::string::npos)
				language.resize(suffix);
			std::replace(language.begin(), language.end(), '_', '-');
			return language;
		}

		return "en-US";
	}
}

std::string reshade::resources::load_string(unsigned short id)
{
	const std::string language = get_current_language();
	if (const char *const text = find_localized_string_linux(language, id))
		return text;
	if (language != "en-US")
		if (const char *const text = find_localized_string_linux("en-US", id))
			return text;
	return std::string();
}

std::string reshade::resources::get_current_language()
{
	static const std::string s_system_language = detect_system_language();
	return s_current_language.empty() ? s_system_language : s_current_language;
}
std::string reshade::resources::set_current_language(const std::string &language)
{
	const std::string prev = get_current_language();
	if (language != prev)
		s_current_language = language;
	return prev;
}

std::vector<std::string> reshade::resources::get_languages()
{
	return get_languages_linux();
}

#endif
