#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "OscQuery.h"
#include <httplib.h>
#include <json.hpp>
#include <mdns.h>
#include <vector>
#if _WIN32
#include <iphlpapi.h>
#include <tlhelp32.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#endif
#include <thread>

namespace
{
	using Json = nlohmann::json;
	using namespace std::chrono_literals;
	constexpr char service[] = "_oscjson._tcp.local.";

	int OnRecord(int, const sockaddr*, size_t, mdns_entry_type_t, uint16_t, uint16_t type,
	             uint16_t, uint32_t ttl, const void* data, size_t size, size_t offset, size_t,
	             size_t record, size_t length, void* context)
	{
		if (type != MDNS_RECORDTYPE_SRV || !ttl)
			return 0;
		char buffer[512];
		auto name = mdns_string_extract(data, size, &offset, buffer, sizeof(buffer));
		std::string instance(name.str, name.length);
		if (instance.find("VRChat-Client") != 0 || instance.find(service) == std::string::npos)
			return 0;
		auto srv = mdns_record_parse_srv(data, size, record, length, buffer, sizeof(buffer));
		auto& ports = *static_cast<std::set<int>*>(context);
		if (srv.port && ports.size() < 8)
			ports.insert(srv.port);
		return 0;
	}

	std::set<uint32_t> Interfaces()
	{
		std::set<uint32_t> addresses{htonl(INADDR_LOOPBACK)};
#if _WIN32
		ULONG size = 15000;
		std::vector<unsigned char> storage(size);
		const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
		for (int retry = 0; retry < 3; ++retry)
		{
			auto adapter = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
			auto result = GetAdaptersAddresses(AF_INET, flags, nullptr, adapter, &size);
			if (result == ERROR_BUFFER_OVERFLOW)
			{
				storage.resize(size);
				continue;
			}
			if (result != NO_ERROR)
				break;
			for (; adapter; adapter = adapter->Next)
			{
				if (adapter->OperStatus != IfOperStatusUp || (adapter->Flags & IP_ADAPTER_NO_MULTICAST))
					continue;
				for (auto addr = adapter->FirstUnicastAddress; addr; addr = addr->Next)
				{
					auto ip = addr->Address.lpSockaddr;
					if (ip && ip->sa_family == AF_INET)
						addresses.insert(reinterpret_cast<sockaddr_in*>(ip)->sin_addr.s_addr);
				}
			}
			break;
		}
#else
		ifaddrs* list = nullptr;
		if (getifaddrs(&list) == 0)
		{
			for (auto item = list; item; item = item->ifa_next)
				if (item->ifa_addr && item->ifa_addr->sa_family == AF_INET &&
				    (item->ifa_flags & IFF_UP) && (item->ifa_flags & IFF_MULTICAST))
					addresses.insert(reinterpret_cast<sockaddr_in*>(item->ifa_addr)->sin_addr.s_addr);
			freeifaddrs(list);
		}
#endif
		return addresses;
	}

	std::set<int> Discover()
	{
		// Some responders multicast their answers even for a one-shot query.
		sockaddr_in multicast{};
		multicast.sin_family = AF_INET;
		multicast.sin_port = htons(MDNS_PORT);
		// The default multicast route may point at a virtual adapter that VRChat doesn't use.
		std::vector<int> sockets{mdns_socket_open_ipv4(&multicast)};
		for (auto address : Interfaces())
		{
			sockaddr_in local{};
			local.sin_family = AF_INET;
			local.sin_addr.s_addr = address;
			sockets.push_back(mdns_socket_open_ipv4(&local));
		}
		alignas(uint32_t) char buffer[16384]{};
		std::set<int> ports;
		for (int fd : sockets)
			if (fd >= 0)
				mdns_query_send(fd, MDNS_RECORDTYPE_PTR, MDNS_STRING_CONST(service), buffer, sizeof(buffer), 0);
		for (int i = 0; i < 30; ++i)
		{
			std::this_thread::sleep_for(15ms);
			for (int fd : sockets)
				if (fd >= 0)
					for (int j = 0; j < 16; ++j)
						if (!mdns_query_recv(fd, buffer, sizeof(buffer), OnRecord, &ports, 0))
							break;
		}
		for (int fd : sockets)
			if (fd >= 0)
				mdns_socket_close(fd);
		return ports;
	}

#if _WIN32
	std::set<int> LocalVRChatPorts()
	{
		// The process list gives us the executable name without opening the game process.
		HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
		if (snapshot == INVALID_HANDLE_VALUE)
			return {};
		std::set<DWORD> clients;
		PROCESSENTRY32W entry{};
		entry.dwSize = sizeof(entry);
		if (Process32FirstW(snapshot, &entry))
		{
			do
			{
				if (_wcsicmp(entry.szExeFile, L"VRChat.exe") == 0)
					clients.insert(entry.th32ProcessID);
			} while (Process32NextW(snapshot, &entry));
		}
		CloseHandle(snapshot);
		if (clients.empty())
			return {};

		std::set<int> ports;
		DWORD size = 0;
		std::vector<unsigned char> storage;
		// The number of listeners can change between the size query and the read.
		for (int attempt = 0; attempt < 3; ++attempt)
		{
			auto result = GetExtendedTcpTable(storage.data(), &size, FALSE, AF_INET,
			                                  TCP_TABLE_OWNER_PID_LISTENER, 0);
			if (result == ERROR_INSUFFICIENT_BUFFER)
			{
				storage.resize(size);
				continue;
			}
			if (result != NO_ERROR || storage.empty())
				break;
			auto table = reinterpret_cast<const MIB_TCPTABLE_OWNER_PID*>(storage.data());
			for (DWORD i = 0; i < table->dwNumEntries; ++i)
			{
				const auto& row = table->table[i];
				if (row.dwLocalAddr == htonl(INADDR_LOOPBACK) && clients.count(row.dwOwningPid))
					ports.insert(ntohs(static_cast<u_short>(row.dwLocalPort)));
			}
			break;
		}
		return ports;
	}
#endif

	Json Get(const std::string& host, int port, const char* path)
	{
		httplib::Client client(host, port);
		client.set_connection_timeout(300ms);
		client.set_read_timeout(500ms);
		client.set_max_timeout(800ms);
		std::string body;
		auto result = client.Get(path, [&](const char* bytes, size_t length) {
			if (body.size() + length > 4 * 1024 * 1024)
				return false;
			body.append(bytes, length);
			return true;
		});
		if (!result || result->status != 200)
			return {};
		return Json::parse(body, nullptr, false);
	}

	int FindServer(const std::string& host, int oscPort, int queryPort)
	{
		// Discovery supplies a candidate HTTP port only. Never redirect key traffic to an advertised IP.
		auto matches = [&](int port) {
			auto info = Get(host, port, "/?HOST_INFO");
			return info.is_object() && info["NAME"].is_string() &&
			       info["NAME"].get_ref<const std::string&>().find("VRChat-Client") == 0 &&
			       info["OSC_PORT"] == oscPort;
		};
		if (queryPort)
			return matches(queryPort) ? queryPort : 0;

		for (int port : Discover())
			if (matches(port))
				return port;
#if _WIN32
		if (host == "127.0.0.1")
		{
			for (int port : LocalVRChatPorts())
				if (matches(port))
					return port;
		}
#endif
		return 0;
	}

	std::string AvatarId(const Json& node)
	{
		auto value = node.find("VALUE");
		if (value != node.end() && value->is_array() && !value->empty() && value->front().is_string())
			return value->front().get<std::string>();
		return {};
	}
}

void OscQuery::Reset()
{
	*this = OscQuery{};
}

const AvatarParameters& OscQuery::Poll(const std::string& destinationHost, int oscPort, int queryPort)
{
#if _WIN32
	// VRChat binds its HTTP server to the numeric IPv4 loopback address.
	const std::string host = _stricmp(destinationHost.c_str(), "localhost") == 0 ? "127.0.0.1" : destinationHost;
#else
	const auto& host = destinationHost;
#endif
	const auto endpoint = host + ":" + std::to_string(oscPort) + ":" + std::to_string(queryPort);
	if (destination != endpoint)
	{
		Reset();
		destination = endpoint;
	}
	auto now = Clock::now();
	if (now < nextCheck)
		return avatar;

	if (!port && !host.empty() && oscPort > 0 && oscPort <= 65535 && queryPort >= 0 && queryPort <= 65535)
		port = FindServer(host, oscPort, queryPort);
	if (port)
	{
		// Polling works even when the app starts after the avatar loaded, without taking OSC port 9001.
		if (!avatar.id.empty() && now < nextTree && AvatarId(Get(host, port, "/avatar/change")) == avatar.id)
		{
			nextCheck = now + 400ms;
			return avatar;
		}
		auto tree = Get(host, port, "/avatar");
		if (tree.is_object() && tree["CONTENTS"].is_object())
		{
			auto& nodes = tree["CONTENTS"];
			avatar = {};
			avatar.id = AvatarId(nodes["change"]);
			auto& params = nodes["parameters"];
			if (params.is_object() && params["CONTENTS"].is_object())
			{
				for (auto& item : params["CONTENTS"].items())
					avatar.names.insert(item.key());
			}
			nextCheck = now + (avatar.id.empty() ? 800ms : 400ms);
			// A re-upload can change the parameters without changing the avatar ID.
			nextTree = now + (avatar.names.empty() ? 1s : 5s);
			return avatar;
		}
	}
	port = 0;
	avatar = {};
	nextCheck = Clock::now() + 2s;
	return avatar;
}
