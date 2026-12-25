#include "dll_log.hpp"
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

static FILE *s_log_file = nullptr;
static std::mutex s_log_mutex;

bool reshade::log::open_log_file(const std::filesystem::path &path, std::error_code &ec)
{
	const std::lock_guard<std::mutex> lock(s_log_mutex);

	if (s_log_file != nullptr)
		fclose(s_log_file);

	std::filesystem::create_directories(path.parent_path(), ec);
	if (ec)
		return false;

	s_log_file = fopen(path.c_str(), "w");
	if (s_log_file == nullptr)
		ec.assign(errno, std::generic_category());
	return s_log_file != nullptr;
}

void reshade::log::message(level level, const char *format, ...)
{
	constexpr const char *const level_names[] = { "ERROR", "WARN ", "INFO ", "DEBUG" };
	if (static_cast<size_t>(level) > std::size(level_names))
		level = level::debug;

	const auto now = std::chrono::system_clock::now();
	const std::time_t now_seconds = std::chrono::system_clock::to_time_t(now);
	const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
	std::tm time = {};
	localtime_r(&now_seconds, &time);

	char prefix[128];
	size_t prefix_length = std::strftime(prefix, sizeof(prefix),
#if RESHADE_VERBOSE_LOG
		"%Y-%m-%dT"
#endif
		"%H:%M:%S", &time);
	prefix_length += std::snprintf(prefix + prefix_length, sizeof(prefix) - prefix_length, ":%03d [%5zu] | %s | ",
		static_cast<int>(milliseconds), std::hash<std::thread::id>()(std::this_thread::get_id()), level_names[static_cast<size_t>(level) - 1]);

	va_list args, args_copy;
	va_start(args, format);
	va_copy(args_copy, args);
	const int length = std::vsnprintf(nullptr, 0, format, args_copy);
	va_end(args_copy);

	std::string line_string(prefix, prefix_length);
	if (length > 0)
	{
		line_string.resize(prefix_length + length + 1);
		std::vsnprintf(line_string.data() + prefix_length, length + 1, format, args);
		line_string.pop_back();
	}
	va_end(args);

	line_string += '\n';

	const std::lock_guard<std::mutex> lock(s_log_mutex);
	if (s_log_file != nullptr)
	{
		fwrite(line_string.data(), 1, line_string.size(), s_log_file);
		fflush(s_log_file);
	}
}
