#include "PCH.h"
#include "AvatarConfigScanner.h"
#include "UserKey.h"
#include "Path.h"

#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <utility>
#if _WIN32
#include <shlobj.h>
#endif

namespace fs = std::filesystem;

auto AvatarConfigScanner::Scan() -> Result
{
	std::error_code ec;
	std::unordered_map<fs::path::string_type, Entry> scanned;

	for (const fs::path& oscDir : GetOSCConfigDirs())
	{
		if (!fs::is_directory(oscDir, ec))
			continue;

		for (const auto& user : fs::directory_iterator(oscDir, ec))
		{
			const fs::path avatarsDir = user.path() / "Avatars";
			if (!fs::is_directory(avatarsDir, ec))
				continue;

			for (const auto& file : fs::directory_iterator(avatarsDir, ec))
			{
				if (file.path().extension() == ".json")
					ScanFile(file.path(), scanned);
			}
		}
	}

	const fs::path saltList = GetSaltListFile();
	if (!saltList.empty() && fs::is_regular_file(saltList, ec))
		ScanFile(saltList, scanned);

	cache = std::move(scanned); // Drops deleted files

	Result result;
	std::vector<std::pair<fs::file_time_type, std::string>> found;
	const Entry* legacy = nullptr;
	for (const auto& [path, entry] : cache)
	{
		for (const auto& salt : entry.salts)
			found.emplace_back(entry.time, salt);
		if (entry.legacySwitchCount > 0 && (legacy == nullptr || entry.time > legacy->time))
			legacy = &entry;
	}
	std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first > b.first; });

	for (auto& [time, salt] : found)
	{
		if (std::find(result.salts.begin(), result.salts.end(), salt) == result.salts.end())
			result.salts.push_back(std::move(salt));
	}
	if (legacy != nullptr)
		result.legacySwitchCount = legacy->legacySwitchCount;
	return result;
}

void AvatarConfigScanner::ScanFile(const fs::path& file, std::unordered_map<fs::path::string_type, Entry>& scanned)
{
	std::error_code ec;
	auto time = fs::last_write_time(file, ec);
	if (ec)
		return;

	const fs::path::string_type& key = file.native();
	auto cached = cache.find(key);
	if (cached != cache.end() && cached->second.time == time)
		scanned.emplace(key, std::move(cached->second));
	else
	{
		Entry entry{ time };
		Parse(file, entry);
		scanned.emplace(key, std::move(entry));
	}
}

#if _WIN32
static auto GetLocalLowDir() -> fs::path
{
	PWSTR localLow = nullptr;
	fs::path result;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppDataLow, 0, nullptr, &localLow)))
		result = localLow;
	CoTaskMemFree(localLow);
	return result;
}

auto AvatarConfigScanner::GetVRChatLocalLowDirs() -> std::vector<fs::path>
{
	fs::path localLow = GetLocalLowDir();
	if (localLow.empty())
		return {};
	return { localLow };
}

auto AvatarConfigScanner::GetSaltListFile() -> fs::path
{
	const fs::path localLow = GetLocalLowDir();
	return localLow.empty() ? fs::path() : localLow / "ShellProtector" / "salts.txt";
}
#else
namespace
{
	constexpr const char* VRCHAT_STEAM_APP_ID = "438100";

	// The install folders of native, Flatpak and Snap Steam. ~/.steam/steam and ~/.steam/root usually link to one of them.
	auto GetSteamRoots() -> std::vector<fs::path>
	{
		std::vector<fs::path> roots;
		const fs::path dataHome = Path::GetDataHome();
		if (!dataHome.empty())
			roots.push_back(dataHome / "Steam");
		const fs::path home = Path::GetHomeDir();
		if (!home.empty())
		{
			roots.push_back(home / ".steam" / "steam");
			roots.push_back(home / ".steam" / "root");
			roots.push_back(home / ".local" / "share" / "Steam");
			roots.push_back(home / ".var" / "app" / "com.valvesoftware.Steam" / ".local" / "share" / "Steam");
			roots.push_back(home / "snap" / "steam" / "common" / ".local" / "share" / "Steam");
		}
		return roots;
	}

	// The other Steam libraries are listed in steamapps/libraryfolders.vdf as "path"		"/mnt/games/SteamLibrary"
	void AddLibraryFolders(const fs::path& steamRoot, std::vector<fs::path>& libraries)
	{
		std::ifstream stream(steamRoot / "steamapps" / "libraryfolders.vdf", std::ios::binary);
		if (!stream)
			return;
		std::stringstream buffer;
		buffer << stream.rdbuf();
		const std::string text = buffer.str();

		const std::string key = "\"path\"";
		for (std::size_t pos = text.find(key); pos != std::string::npos; pos = text.find(key, pos + 1))
		{
			std::size_t i = pos + key.size();
			while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
				++i;
			if (i >= text.size() || text[i] != '"')
				continue;

			std::string path;
			for (++i; i < text.size() && text[i] != '"' && text[i] != '\n'; ++i)
			{
				if (text[i] == '\\' && i + 1 < text.size())
					++i; // VDF escapes '\' and '"' with a backslash
				path += text[i];
			}
			if (!path.empty() && path[0] == '/')
				libraries.emplace_back(path);
		}
	}
}

auto AvatarConfigScanner::GetVRChatLocalLowDirs() -> std::vector<fs::path>
{
	std::error_code ec;
	std::vector<fs::path> libraries;
	for (const fs::path& root : GetSteamRoots())
	{
		if (!fs::is_directory(root, ec))
			continue;
		libraries.push_back(root);
		AddLibraryFolders(root, libraries);
	}

	// Proton gives VRChat a Wine prefix next to the library it is installed in. Its Windows user is steamuser.
	std::vector<fs::path> result;
	for (const fs::path& library : libraries)
	{
		const fs::path users = library / "steamapps" / "compatdata" / VRCHAT_STEAM_APP_ID / "pfx" / "drive_c" / "users";
		if (!fs::is_directory(users, ec))
			continue;
		for (const auto& user : fs::directory_iterator(users, ec))
		{
			const fs::path localLow = user.path() / "AppData" / "LocalLow";
			if (!fs::is_directory(localLow / "VRChat", ec))
				continue;
			// The roots link to each other, so the same prefix is found more than once
			fs::path canonical = fs::canonical(localLow, ec);
			if (ec)
				canonical = localLow;
			if (std::find(result.begin(), result.end(), canonical) == result.end())
				result.push_back(std::move(canonical));
		}
	}
	return result;
}

// Unity's LocalApplicationData on Linux and macOS
auto AvatarConfigScanner::GetSaltListFile() -> fs::path
{
	const fs::path dataHome = Path::GetDataHome();
	return dataHome.empty() ? fs::path() : dataHome / "ShellProtector" / "salts.txt";
}
#endif

auto AvatarConfigScanner::GetOSCConfigDirs() -> std::vector<fs::path>
{
	std::vector<fs::path> dirs = GetVRChatLocalLowDirs();
	for (fs::path& dir : dirs)
		dir = dir / "VRChat" / "VRChat" / "OSC";
	return dirs;
}

void AvatarConfigScanner::Parse(const fs::path& file, Entry& entry)
{
	std::ifstream stream(file, std::ios::binary);
	if (!stream)
		return;
	std::stringstream buffer;
	buffer << stream.rdbuf();
	const std::string text = buffer.str();

	const std::string prefix = UserKey::SALT_PARAMETER_PREFIX;
	for (std::size_t pos = text.find(prefix); pos != std::string::npos; pos = text.find(prefix, pos + 1))
	{
		std::string salt = text.substr(pos + prefix.size(), UserKey::SALT_HEX_LENGTH);
		if (UserKey::IsValidSalt(salt) && std::find(entry.salts.begin(), entry.salts.end(), salt) == entry.salts.end())
			entry.salts.push_back(std::move(salt));
	}

	// The name appears as "name": "encrypt_switch0" and in the address /avatar/parameters/encrypt_switch0.
	// Newer avatars obfuscate their parameter names, so only 2.7.0 and earlier have it.
	const std::string switchName = "encrypt_switch";
	for (std::size_t pos = text.find(switchName); pos != std::string::npos; pos = text.find(switchName, pos + 1))
	{
		if (pos == 0 || (text[pos - 1] != '"' && text[pos - 1] != '/'))
			continue;
		std::size_t end = pos + switchName.size();
		int index = 0;
		bool hasDigit = false;
		while (end < text.size() && std::isdigit(static_cast<unsigned char>(text[end])) && index < 100)
		{
			index = index * 10 + (text[end++] - '0');
			hasDigit = true;
		}
		if (hasDigit && (end == text.size() || text[end] == '"') && index + 1 > entry.legacySwitchCount)
			entry.legacySwitchCount = index + 1;
	}
}
