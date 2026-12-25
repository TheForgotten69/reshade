#pragma once

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace reshade::utils
{
	inline std::filesystem::path xdg_path(const char *variable, const char *fallback)
	{
		if (const char *value = std::getenv(variable); value != nullptr && value[0] != '\0')
			if (std::filesystem::path path = std::filesystem::u8path(value); path.is_absolute())
				return path;

		if (const char *home = std::getenv("HOME"); home != nullptr && home[0] != '\0')
			if (std::filesystem::path path = std::filesystem::u8path(home); path.is_absolute())
				return path / fallback;

		return {};
	}

	inline bool normalize_file_name_case(const std::filesystem::path &path)
	{
		const auto lower = [](std::string value) {
			for (char &c : value)
				c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return value;
		};

		std::error_code ec;
		if (std::filesystem::is_regular_file(path, ec))
			return true;

		const std::string expected = lower(path.filename().u8string());
		for (std::filesystem::directory_iterator it(path.parent_path(), ec), end; !ec && it != end; it.increment(ec))
		{
			if (lower(it->path().filename().u8string()) == expected && it->is_regular_file(ec))
			{
				std::filesystem::rename(it->path(), path, ec);
				break;
			}
		}

		return std::filesystem::is_regular_file(path, ec);
	}

	inline bool publish_file(const std::filesystem::path &staged, const std::filesystem::path &destination, std::error_code &ec)
	{
		std::filesystem::create_hard_link(staged, destination, ec);
		if (ec == std::errc::file_exists)
			ec.clear();
		else if (ec)
			std::filesystem::rename(staged, destination, ec);

		std::error_code remove_ec;
		std::filesystem::remove(staged, remove_ec);
		return !ec;
	}

	inline std::vector<std::filesystem::path> find_addon_files(const std::filesystem::path &user_directory, const std::filesystem::path &installed_directory)
	{
		std::vector<std::filesystem::path> directories;
		for (const auto &directory : { user_directory, installed_directory })
			if (!directory.empty())
				directories.insert(directories.end(), { directory / "addon", directory });

		std::vector<std::filesystem::path> files;
		for (const auto &directory : directories)
		{
			std::error_code ec;
			for (std::filesystem::directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, ec), end;
				!ec && it != end; it.increment(ec))
			{
				const auto &path = it->path();
				if (path.extension() != ".addon" && path.extension() != ".addon64")
					continue;
				if (std::none_of(files.begin(), files.end(), [&path](const auto &file) { return file.filename() == path.filename(); }))
					files.push_back(path);
			}
		}
		return files;
	}
}
