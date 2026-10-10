#pragma once
#include <filesystem>

namespace Path
{
	auto GetExePath() -> std::filesystem::path;
	auto GetExeDir() -> std::filesystem::path;
#if !_WIN32
	// Empty if HOME isn't set and the user has no passwd entry
	auto GetHomeDir() -> std::filesystem::path;
	// $XDG_DATA_HOME, ~/.local/share by default
	auto GetDataHome() -> std::filesystem::path;
	// $XDG_CONFIG_HOME, ~/.config by default
	auto GetConfigHome() -> std::filesystem::path;
#endif
}
