#include "PCH.h"
#include "Path.h"

#include <cstdlib>
#if !_WIN32
#include <pwd.h>
#include <unistd.h>
#endif

auto Path::GetExePath() -> std::filesystem::path
{
#if _WIN32
	std::wstring buffer(MAX_PATH, L'\0');
	while (true)
	{
		DWORD len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
		if (len == 0)
			return {};
		if (len < buffer.size())
		{
			buffer.resize(len);
			return buffer;
		}
		buffer.resize(buffer.size() * 2); // Path was truncated
	}
#else
	std::error_code ec;
	return std::filesystem::read_symlink("/proc/self/exe", ec);
#endif
}

auto Path::GetExeDir() -> std::filesystem::path
{
	auto exePath = GetExePath();
	if (exePath.empty())
		return std::filesystem::current_path();
	return exePath.parent_path();
}

#if !_WIN32
// Relative paths in these variables are invalid and must be ignored (XDG Base Directory Specification)
static auto GetEnvPath(const char* name) -> std::filesystem::path
{
	const char* value = std::getenv(name);
	return value != nullptr && value[0] == '/' ? std::filesystem::path(value) : std::filesystem::path();
}

static auto GetXdgDir(const char* name, const char* defaultDir) -> std::filesystem::path
{
	auto dir = GetEnvPath(name);
	if (dir.empty())
	{
		auto home = Path::GetHomeDir();
		if (!home.empty())
			dir = home / defaultDir;
	}
	return dir;
}

auto Path::GetHomeDir() -> std::filesystem::path
{
	auto home = GetEnvPath("HOME");
	if (home.empty())
	{
		if (const passwd* pw = getpwuid(getuid()); pw != nullptr && pw->pw_dir != nullptr)
			home = pw->pw_dir;
	}
	return home;
}

auto Path::GetDataHome() -> std::filesystem::path
{
	return GetXdgDir("XDG_DATA_HOME", ".local/share");
}

auto Path::GetConfigHome() -> std::filesystem::path
{
	return GetXdgDir("XDG_CONFIG_HOME", ".config");
}
#endif
