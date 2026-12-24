#include "PCH.h"
#include "Core.h"
#include "OscQuery.h"
#include <algorithm>
#include "Settings.h"
#include "SHA256.h"
#include "UserKey.h"
#include "AvatarConfigScanner.h"
#include "Path.h"
#include "AutoStart.h"
#if __linux__
#include "AppIndicatorLoader.h"
#endif

#include <iostream>
#include <cmath>
#include <cstdio>
#include <string>
#include <thread>
#include <memory>
#include <array>
#include <map>
#include <vector>
#include <chrono>

static auto LoadTrayIcon() -> Tray::Icon
{
#if _WIN32
	const auto iconPath = Path::GetExeDir() / "icon.ico";
	// Load with the wide-char API so non-ASCII install paths work
	return Tray::Icon(static_cast<HICON>(LoadImageW(nullptr, iconPath.c_str(), IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE)));
#else
	// AppIndicator takes an icon file path or an icon theme name, and can't read .ico
	const auto pngPath = Path::GetExeDir() / "icon.png";
	std::error_code ec;
	if (std::filesystem::is_regular_file(pngPath, ec))
		return Tray::Icon(pngPath.string());
	return Tray::Icon("dialog-password");
#endif
}

Core::Core() :
	tray("Shell Protector OSC", LoadTrayIcon())
{
	bAutoStart = AutoStart::IsEnabled();

	Settings settings;
	if (!settings.Load())
		osc.AddLog("Can't load save file");
	else
	{
		std::snprintf(password, sizeof(password), "%s", settings.password.c_str());
		port = settings.port;
		sendToAll = settings.sendToAll;
		queryPort = settings.queryPort;
		bParameterMultiplexing = settings.bParameterMultiplexing;
		refreshRate = settings.refreshRate;
		bStartAndHide = settings.bStartAndHide;
		std::snprintf(ip, sizeof(ip), "%s", settings.ip.c_str());
		if (bStartAndHide)
			bHideWindow = true;
	}
	std::cout << "Load save file\n";

	if (!HasTray())
		osc.AddLog("No tray icon: install libayatana-appindicator3 or libappindicator3. The window can't be hidden without it.");
}

Core::~Core()
{
	tray.exit();

	if (bSave)
	{
		Settings settings;
		settings.password = password;
		settings.port = port;
		settings.sendToAll = sendToAll;
		settings.queryPort = queryPort;
		settings.bParameterMultiplexing = bParameterMultiplexing;
		settings.refreshRate = refreshRate;
		settings.bStartAndHide = bStartAndHide;
		settings.ip = ip;
		settings.Save();
	}

	if(oscThread.joinable())
		oscThread.join();

	std::cout << "End\n";
}

void Core::Init()
{
	std::cout << "Start...\n";
	osc.Init(ip, port);
	std::cout << "OSC Init\n";

	StartOSCThread();
	InitTray();

	if (bStartAndHide)
		StartOSC();
}

void Core::StartOSC()
{
	bStart.store(true, std::memory_order_release);
}
void Core::StartGestureManagerTest()
{
	gestureManagerTest = true;
	StartOSC();
}

void Core::StopOSC()
{
	gestureManagerTest = false;
	bStart.store(false, std::memory_order_release);
}

void Core::Shutdown()
{
	bStop.store(true, std::memory_order_release);
	bStart.store(false, std::memory_order_release);
}

auto Core::LockSettings() -> std::unique_lock<std::mutex>
{
	return std::unique_lock<std::mutex>(settingsMutex);
}

auto Core::GetOSC() const -> const OSC&
{
	return osc;
}
auto Core::GetOSC() -> OSC&
{
	return osc;
}
bool Core::IsStartAndHide() const
{
	return bStartAndHide;
}
bool Core::IsShowLog() const
{
	return bShowLog;
}
bool Core::IsShowAdvanced() const
{
	return bShowAdvanced;
}
bool Core::IsStarting() const
{
	return bStart.load(std::memory_order_acquire);
}
bool Core::IsFinish() const
{
	return bStop.load(std::memory_order_acquire);
}
bool Core::IsHideWindow() const
{
	return bHideWindow && HasTray();
}
bool Core::HasTray() const
{
#if __linux__
	return AppIndicatorLoader::IsAvailable();
#else
	return true;
#endif
}
int Core::GetProtectedAvatarCount() const
{
	return protectedAvatarCount.load(std::memory_order_acquire);
}

namespace
{
	// The parameters one avatar listens to, and the key bytes to send to them
	struct Target
	{
		std::string lockAddr;
		std::array<std::string, 4> switchAddrs;
		int switchCount = 4;
		std::string multiplexedKeyAddr;
		std::vector<std::string> keyAddrs; // One per key byte
		std::vector<uint8_t> keyBytes;
		// The multiplexed send of key byte i carries byte i % cycleLength (see LegacyCycleLength)
		int cycleLength = Core::KEY_LENGTH;
		bool multiplexed = false; // Cycle the key bytes through lockAddr, switchAddrs and multiplexedKeyAddr
		bool direct = false; // Send each key byte to its own keyAddrs entry
		bool legacy = false; // Selects the key byte encoding the avatar's animations expect
	};

	// Which protocol an avatar uses depends on its sync speed (ParameterManager on the Unity side):
	// - 1: this app multiplexes the key through encrypt_lock, encrypt_switch* and pkey.
	// - 2 or 4: this app writes each byte to the saved parameter saved_key*, and the avatar syncs them itself
	//   with parameters of other names.
	// Only the compatibility mode sends both protocols.
	auto MakeTarget(const std::string& prefix, const UserKey& key) -> Target
	{
		Target target;
		target.multiplexed = true;
		target.direct = true;
		target.lockAddr = prefix + key.ObfuscateParameter("encrypt_lock");
		for (int bit = 0; bit < static_cast<int>(target.switchAddrs.size()); ++bit)
			target.switchAddrs[bit] = prefix + key.ObfuscateParameter("encrypt_switch" + std::to_string(bit));
		target.multiplexedKeyAddr = prefix + key.ObfuscateParameter("pkey");
		for (int i = 0; i < Core::KEY_LENGTH; ++i)
		{
			target.keyAddrs.push_back(prefix + key.ObfuscateParameter("saved_key" + std::to_string(i)));
			target.keyBytes.push_back(key.GetKeyByte(i));
		}
		return target;
	}

	// Avatars encrypted with ShellProtector 2.7.0 or earlier: plain names and key = password ^ SHA256(password).
	// Without multiplexing they have one synced pkey* per key byte, and those names can't be told apart from the
	// multiplexed ones, so the user picks the protocol.
	auto MakeLegacyTarget(const std::string& prefix, const std::string& password, bool multiplexing, int cycleLength) -> Target
	{
		Target target;
		target.legacy = true;
		target.cycleLength = cycleLength;
		target.multiplexed = multiplexing;
		target.direct = !multiplexing;
		target.lockAddr = prefix + "encrypt_lock";
		for (int bit = 0; bit < static_cast<int>(target.switchAddrs.size()); ++bit)
			target.switchAddrs[bit] = prefix + "encrypt_switch" + std::to_string(bit);
		target.multiplexedKeyAddr = prefix + "pkey";

		SHA256 sha;
		sha.update(password);
		std::unique_ptr<uint8_t[]> digest(sha.digest());
		for (int i = 0; i < Core::KEY_LENGTH; ++i)
		{
			char c = static_cast<std::size_t>(i) < password.size() ? password[i] : 0; // Characters after the terminator count as 0
			target.keyAddrs.push_back(prefix + "pkey" + std::to_string(i));
			target.keyBytes.push_back(static_cast<uint8_t>(c ^ digest[i]));
		}
		return target;
	}

	// 2.7.0 and earlier let the user pick the key length n and gave the avatar ceil(log2(n)) switches. A key of 4 or 8
	// bytes has only 2 or 3, so the avatar sees just the low bits of i and would store byte i in slot i % 4 or i % 8.
	// Sending byte i % 2^switches instead keeps every slot right. 12 byte keys have 4 switches and ignore slots 12 to 15.
	auto LegacyCycleLength(int switchCount) -> int
	{
		if (switchCount <= 0 || switchCount >= 4)
			return Core::KEY_LENGTH;
		return 1 << switchCount;
	}

	using KeyCache = std::map<std::string, UserKey>;

	const UserKey& CachedKey(KeyCache& cache, const std::string& password, const std::string& salt)
	{
		auto it = cache.find(salt);
		if (it == cache.end())
			it = cache.emplace(salt, UserKey::Derive(password, Core::KEY_LENGTH, salt)).first;
		return it->second;
	}

	std::string SelectCurrent(const std::string& prefix, const AvatarParameters& avatar, const std::string& password,
	                          KeyCache& cache, std::vector<Target>& targets)
	{
		const auto& names = avatar.names;
		const std::string saltPrefix = UserKey::SALT_PARAMETER_PREFIX;
		std::string salt;
		for (const auto& name : names)
		{
			if (name.find(saltPrefix) != 0 || !UserKey::IsValidSalt(name.substr(saltPrefix.size())))
				continue;
			if (!salt.empty())
				return "Multiple salts, paused";
			salt = name.substr(saltPrefix.size());
		}

		if (!salt.empty())
		{
			auto target = MakeTarget(prefix, CachedKey(cache, password, salt));
			auto has = [&](const std::string& address) {
				return names.count(address.substr(prefix.size())) != 0;
			};
			target.multiplexed = has(target.lockAddr) && has(target.multiplexedKeyAddr) &&
				std::all_of(target.switchAddrs.begin(), target.switchAddrs.end(), has);
			target.direct = std::all_of(target.keyAddrs.begin(), target.keyAddrs.end(), has);
			if (target.multiplexed == target.direct)
				return "Check password or config";
			targets.push_back(std::move(target));
			return targets.back().direct ? "Sync 2/4" : "Sync 1";
		}

		int switches = 0;
		while (switches < 4 && names.count("encrypt_switch" + std::to_string(switches)))
			++switches;
		bool mux = switches >= 2 && names.count("encrypt_lock") && names.count("pkey");
		int bytes = 0;
		while (bytes < Core::KEY_LENGTH && names.count("pkey" + std::to_string(bytes)))
			++bytes;
		// A lone pkey0 on an unrelated avatar is not enough to identify a legacy key.
		if (!mux && (bytes == 0 || bytes % 4 != 0))
			return "No protected avatar";
		auto target = MakeLegacyTarget(prefix, password, mux, LegacyCycleLength(switches));
		target.switchCount = switches;
		target.keyAddrs.resize(bytes);
		targets.push_back(std::move(target));
		return "Legacy avatar";
	}

	// Avatars map the key parameter p in [-1, 1] to the key byte (p + 1) * 127 (AnimatorManager.CreateKeyCurve on the Unity side).
	// Remote players receive synced floats as multiples of 1/127, so b = p * 127 + 127 arrives exactly.
	// UserKey never produces 255, which this can't encode.
	auto EncodeKeyByte(uint8_t value) -> float
	{
		return (value - 127) / 127.0f;
	}

	// 2.7.0 and earlier map p to (p + 1) * 128, which isn't on the 1/127 grid: remote players decode 64 and 192 wrong.
	auto EncodeLegacyKeyByte(uint8_t value) -> float
	{
		const float factor = 10000.0f;
		float pwd = 1 - value / 128.0f;
		return -(roundf(pwd * factor) / factor); //Rounding to 4 digits
	}
}

void Core::StartOSCThread()
{
	oscThread = std::thread([&]
	{
		const std::string paramPrefix = "/avatar/parameters/";
		AvatarConfigScanner scanner;
		// Derived keys by salt. PBKDF2 is slow on purpose, so keep them until the password changes.
		KeyCache userKeys;
		std::string derivedKey;
		OscQuery query;
		using namespace std::chrono_literals;
		while (!bStop.load())
		{
			if (!bStart.load())
			{
				query.Reset();
				std::this_thread::sleep_for(100ms);
				continue;
			}

			std::string key, host;
			int rate, oscPort, httpPort;
			bool multiplexing, all;
			{
				auto lock = LockSettings();
				key = password;
				rate = refreshRate;
				oscPort = port;
				host = ip;
				multiplexing = bParameterMultiplexing;
				all = SendsToAll();
				httpPort = queryPort;
			}
			auto unchanged = [&] {
				auto lock = LockSettings();
				return bStart.load() && !bStop.load() && all == SendsToAll() && key == password &&
				       oscPort == port && host == ip && rate == refreshRate &&
				       (!all || multiplexing == bParameterMultiplexing) && httpPort == queryPort;
			};
			if (key != derivedKey)
			{
				userKeys.clear();
				derivedKey = key;
			}

			AvatarParameters avatar;
			std::vector<Target> targets;
			if (all)
			{
				query.Reset();
				const auto scan = scanner.Scan();
				for (const auto& salt : scan.salts)
				{
					if (!unchanged())
						break;
					targets.push_back(MakeTarget(paramPrefix, CachedKey(userKeys, key, salt)));
				}
				protectedAvatarCount.store(static_cast<int>(targets.size()));
				targets.push_back(MakeLegacyTarget(paramPrefix, key, multiplexing, LegacyCycleLength(scan.legacySwitchCount)));
			}
			else
			{
				avatar = query.Poll(host, oscPort, httpPort);
				auto status = query.Connected() ? SelectCurrent(paramPrefix, avatar, key, userKeys, targets)
				                                : "Waiting for VRChat";
				auto lock = LockSettings();
				queryStatus = status;
			}

			auto current = [&] {
				if (!all)
				{
					const auto& live = query.Poll(host, oscPort, httpPort);
					if (live.id != avatar.id || live.names != avatar.names)
						return false;
				}
				return unchanged();
			};
			auto wait = [&](std::chrono::milliseconds duration) {
				auto until = std::chrono::steady_clock::now() + duration;
				do
				{
					std::this_thread::sleep_until((std::min)(until, std::chrono::steady_clock::now() + 100ms));
					if (!current())
						return false;
				} while (std::chrono::steady_clock::now() < until);
				return true;
			};
			if (targets.empty())
			{
				std::this_thread::sleep_for(200ms);
				continue;
			}

			osc.SetOSCAddress(host);
			osc.SetOSCPort(oscPort);
			for (int i = 0; i < KEY_LENGTH && current(); ++i)
			{
				for (const auto& target : targets)
				{
					if (target.multiplexed)
					{
						osc.SendOSC(target.lockAddr, true);
						for (int bit = target.switchCount - 1; bit >= 0; --bit)
							osc.SendOSC(target.switchAddrs[bit], ((i >> bit) & 1) == 1);
					}
				}
				for (const auto& target : targets)
				{
					auto encode = target.legacy ? EncodeLegacyKeyByte : EncodeKeyByte;
					if (target.multiplexed)
						osc.SendOSC(target.multiplexedKeyAddr, encode(target.keyBytes[i % target.cycleLength]));
					if (target.direct && i < static_cast<int>(target.keyAddrs.size()))
						osc.SendOSC(target.keyAddrs[i], encode(target.keyBytes[i]));
				}
				if (!wait(std::chrono::milliseconds(rate)))
					break;
				for (const auto& target : targets)
					if (target.multiplexed)
						osc.SendOSC(target.lockAddr, false);
				if (!wait(100ms))
					break;
				if (i == KEY_LENGTH - 1)
					wait(1s);
			}
		}
	});
	std::cout << "Thread Init\n";
}

void Core::InitTray()
{
	tray.addEntry(Tray::Button("Show window", [&]()
	{
		bHideWindow = false;
	}));

	tray.addEntry(Tray::Button("Exit", [&]()
	{
		Shutdown();
	}));
	std::thread trayThread = std::thread([&]()
	{
		tray.run();
	});
	trayThread.detach();
}
