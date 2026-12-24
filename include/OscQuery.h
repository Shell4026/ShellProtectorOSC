#pragma once
#include <chrono>
#include <set>
#include <string>

struct AvatarParameters
{
	std::string id;
	std::set<std::string> names;
};

class OscQuery
{
public:
	// An empty snapshot always invalidates the previous target, including on transport errors.
	const AvatarParameters& Poll(const std::string& host, int oscPort, int queryPort);
	void Reset();
	bool Connected() const { return port != 0; }
private:
	using Clock = std::chrono::steady_clock;
	std::string destination;
	int port = 0;
	AvatarParameters avatar;
	Clock::time_point nextCheck{};
	Clock::time_point nextTree{};
};
