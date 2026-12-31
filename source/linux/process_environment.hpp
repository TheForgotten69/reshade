#pragma once

#include <filesystem>

namespace reshade::process
{
	bool initialize(const char *vulkan_application_name);
	std::filesystem::path get_log_path();
}
