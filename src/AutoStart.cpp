#include "PCH.h"
#include "AutoStart.h"
#include "Path.h"

#include <fstream>

#if _WIN32
static constexpr const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static constexpr const wchar_t* VALUE_NAME = L"ShellProtectorOSC";

static auto GetCommandLineValue() -> std::wstring
{
	return L"\"" + Path::GetExePath().wstring() + L"\"";
}

bool AutoStart::IsEnabled()
{
	wchar_t value[1024];
	DWORD size = sizeof(value);
	if (RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, VALUE_NAME, RRF_RT_REG_SZ, nullptr, value, &size) != ERROR_SUCCESS)
		return false;
	// Treat as disabled if the registered path points to another (e.g. moved) exe
	return _wcsicmp(value, GetCommandLineValue().c_str()) == 0;
}

bool AutoStart::SetEnabled(bool enable)
{
	HKEY key;
	if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
		return false;

	LSTATUS result;
	if (enable)
	{
		std::wstring cmd = GetCommandLineValue();
		result = RegSetValueExW(key, VALUE_NAME, 0, REG_SZ,
			reinterpret_cast<const BYTE*>(cmd.c_str()), static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
	}
	else
	{
		result = RegDeleteValueW(key, VALUE_NAME);
		if (result == ERROR_FILE_NOT_FOUND)
			result = ERROR_SUCCESS;
	}
	RegCloseKey(key);
	return result == ERROR_SUCCESS;
}
#else
// XDG autostart: desktop environments launch the .desktop files in ~/.config/autostart on login
static auto GetDesktopFilePath() -> std::filesystem::path
{
	auto configHome = Path::GetConfigHome();
	if (configHome.empty())
		return {};
	return configHome / "autostart" / "ShellProtectorOSC.desktop";
}

// The Exec value of the desktop entry: the exe path as one quoted argument
static auto GetExecValue() -> std::string
{
	std::string quoted = "\"";
	for (char c : Path::GetExePath().string())
	{
		if (c == '"' || c == '`' || c == '$' || c == '\\')
			quoted += '\\';
		quoted += c;
	}
	quoted += '"';

	// Exec is a string value, which escapes backslashes once more, and %% is a literal %
	std::string exec;
	for (char c : quoted)
	{
		if (c == '\\' || c == '%')
			exec += c;
		exec += c;
	}
	return exec;
}

bool AutoStart::IsEnabled()
{
	const auto path = GetDesktopFilePath();
	if (path.empty())
		return false;
	std::ifstream f(path);
	std::string line;
	while (std::getline(f, line))
	{
		// Treat as disabled if the entry points to another (e.g. moved) exe
		if (line.rfind("Exec=", 0) == 0)
			return line.substr(5) == GetExecValue();
	}
	return false;
}

bool AutoStart::SetEnabled(bool enable)
{
	const auto path = GetDesktopFilePath();
	if (path.empty())
		return false;

	std::error_code ec;
	if (!enable)
	{
		std::filesystem::remove(path, ec);
		return !ec;
	}

	std::filesystem::create_directories(path.parent_path(), ec);
	std::ofstream f(path, std::ios::trunc);
	f << "[Desktop Entry]\n"
		<< "Type=Application\n"
		<< "Name=Shell Protector OSC\n"
		<< "Exec=" << GetExecValue() << "\n"
		<< "Terminal=false\n"
		<< "X-GNOME-Autostart-enabled=true\n";
	f.close();
	return !f.fail();
}
#endif
