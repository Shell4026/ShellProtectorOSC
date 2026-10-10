#pragma once

// Starts the program on login: HKCU\...\CurrentVersion\Run on Windows, ~/.config/autostart on Linux.
class AutoStart
{
public:
	static bool IsEnabled();
	static bool SetEnabled(bool enable);
};
