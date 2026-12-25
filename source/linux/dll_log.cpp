/*
 * SPDX-License-Identifier: BSD-3-Clause
 */

#include "dll_log.hpp"
#include <cerrno>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <unistd.h>

static FILE *s_log_file = nullptr;

bool reshade::log::open_log_file(const std::filesystem::path &path, std::error_code &ec)
{
	if (s_log_file != nullptr)
		fclose(s_log_file);

	s_log_file = fopen(path.c_str(), "we");
	if (s_log_file == nullptr)
	{
		ec.assign(errno, std::generic_category());
		return false;
	}

	setlinebuf(s_log_file);
	ec.clear();
	return true;
}

void reshade::log::message(level level, const char *format, ...)
{
	if (s_log_file == nullptr)
		return;

	static constexpr char level_names[][6] = { "ERROR", "WARN ", "INFO ", "DEBUG" };

	const auto now = std::chrono::system_clock::now();
	const std::time_t t = std::chrono::system_clock::to_time_t(now);
	const int milliseconds = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
	std::tm tm;
	localtime_r(&t, &tm);

	va_list args;
	va_start(args, format);
	flockfile(s_log_file);
	fprintf(s_log_file, "%02d:%02d:%02d:%03d [%5d] | %s | ", tm.tm_hour, tm.tm_min, tm.tm_sec, milliseconds, gettid(), level_names[static_cast<size_t>(level) - 1]);
	vfprintf(s_log_file, format, args);
	fputc('\n', s_log_file);
	funlockfile(s_log_file);
	va_end(args);
}
