#pragma once
#include <string>

// Persistent settings stored in save.sav, next to the exe on Windows and in ~/.config/ShellProtectorOSC elsewhere
class Settings
{
public:
	bool Load();
	void Save() const;
public:
	std::string password;
	int port = 9000;
	int refreshRate = 150;
	bool bParameterMultiplexing = true;
	bool sendToAll = false;
	int queryPort = 0;
	bool bStartAndHide = false;
	std::string ip = "127.0.0.1";
};
