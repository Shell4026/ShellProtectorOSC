#include "PCH.h"
#include "Settings.h"
#include "Path.h"

#include <fstream>

// Next to the exe on Windows. Elsewhere the exe may sit in a read-only folder such as /usr/bin, so it's in ~/.config.
static auto GetSaveFilePath() -> std::filesystem::path
{
#if _WIN32
	return Path::GetExeDir() / L"save.sav";
#else
	auto configHome = Path::GetConfigHome();
	if (configHome.empty())
		return Path::GetExeDir() / "save.sav";
	return configHome / "ShellProtectorOSC" / "save.sav";
#endif
}

// Reads one line without its line break. Saves written on Windows end lines with \r\n.
static bool ReadLine(std::istream& stream, std::string& line)
{
	if (!std::getline(stream, line))
		return false;
	if (!line.empty() && line.back() == '\r')
		line.pop_back();
	return true;
}

bool Settings::Load()
{
	std::ifstream f(GetSaveFilePath());
	if (!f)
		return false;

	std::string str;
	if (ReadLine(f, str))
		password = str;
	ReadLine(f, str); // The key length index of 1.7 and earlier, now always 16
	if (ReadLine(f, str))
		port = std::stoi(str);
	if (ReadLine(f, str))
		bParameterMultiplexing = std::stoi(str);
	if (ReadLine(f, str))
		refreshRate = std::stoi(str);
	if (ReadLine(f, str))
		bStartAndHide = std::stoi(str);
	if (ReadLine(f, str) && !str.empty())
		ip = str;
	if (ReadLine(f, str))
		sendToAll = str == "1";
	if (ReadLine(f, str) && !str.empty() && str.size() <= 5 && str.find_first_not_of("0123456789") == std::string::npos)
		queryPort = std::stoi(str);
	return true;
}

void Settings::Save() const
{
	const auto path = GetSaveFilePath();
	std::error_code ec;
	std::filesystem::create_directories(path.parent_path(), ec);

	std::ofstream f(path, std::ios::trunc);
	if (!f)
		return;

	f << password;
	f << '\n' << 3; // Keeps the line layout; 3 is the index of 16 in the key length list of 1.7 and earlier
	f << '\n' << port;
	f << '\n' << bParameterMultiplexing;
	f << '\n' << refreshRate;
	f << '\n' << bStartAndHide;
	f << '\n' << ip;
	f << '\n' << sendToAll;
	f << '\n' << queryPort;
	f.close();
#if !_WIN32
	// The file holds the password
	std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
#endif
}
