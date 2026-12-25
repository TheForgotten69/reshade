/*
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "dll_resources.hpp"

#define EMBED_RESOURCE(id, path) \
	asm(".pushsection .rodata\n" \
		".balign 4\n" \
		".local data_" #id "\n" \
		"data_" #id ": .incbin \"" RESHADE_SOURCE_DIR "/" path "\"\n" \
		".local data_" #id "_end\n" \
		"data_" #id "_end:\n" \
		".popsection\n"); \
	extern "C" const char data_##id[], data_##id##_end[]

EMBED_RESOURCE(IMGUI_PS_SPIRV, "res/shaders/imgui_ps_450.spv");
EMBED_RESOURCE(IMGUI_VS_SPIRV, "res/shaders/imgui_vs_450.spv");
EMBED_RESOURCE(LICENSE_RESHADE, "LICENSE.md");
EMBED_RESOURCE(LICENSE_GLAD, "deps/glad/LICENSE");
EMBED_RESOURCE(LICENSE_IMGUI, "deps/imgui/LICENSE.txt");
EMBED_RESOURCE(LICENSE_SPIRV, "deps/spirv/LICENSE");
EMBED_RESOURCE(LICENSE_STB, "deps/stb/LICENSE");
EMBED_RESOURCE(LICENSE_UTFCPP, "deps/utfcpp/LICENSE");
EMBED_RESOURCE(LICENSE_VMA, "deps/vma/LICENSE.txt");
EMBED_RESOURCE(LICENSE_S_JXL, "deps/jxl_simple_lossless/LICENSE");

reshade::resources::data_resource reshade::resources::load_data_resource(unsigned short id)
{
#define RESOURCE_CASE(id) case IDR_##id: return { static_cast<size_t>(data_##id##_end - data_##id), data_##id }
	switch (id)
	{
	RESOURCE_CASE(IMGUI_PS_SPIRV);
	RESOURCE_CASE(IMGUI_VS_SPIRV);
	RESOURCE_CASE(LICENSE_RESHADE);
	RESOURCE_CASE(LICENSE_GLAD);
	RESOURCE_CASE(LICENSE_IMGUI);
	RESOURCE_CASE(LICENSE_SPIRV);
	RESOURCE_CASE(LICENSE_STB);
	RESOURCE_CASE(LICENSE_UTFCPP);
	RESOURCE_CASE(LICENSE_VMA);
	RESOURCE_CASE(LICENSE_S_JXL);
	default:
		return { 0, "" };
	}
}
