// Отдельный файл: winsock2.h должен подключаться раньше windows.h.
#include "lanip.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <vector>

std::string homeAddresses()
{
	const ULONG flags = GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
			    GAA_FLAG_SKIP_DNS_SERVER;
	ULONG size = 16 * 1024;
	std::vector<unsigned char> buffer;
	ULONG result = ERROR_BUFFER_OVERFLOW;
	for (int attempt = 0; attempt < 3 && result == ERROR_BUFFER_OVERFLOW; attempt++) {
		buffer.resize(size);
		result = GetAdaptersAddresses(AF_INET, flags, nullptr,
					      reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data()), &size);
	}
	std::string list;
	if (result != NO_ERROR)
		return list;
	for (auto *a = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buffer.data()); a; a = a->Next) {
		// Шлюз есть только у настоящей сети: так отсеиваются VirtualBox и похожие адаптеры.
		if (a->OperStatus != IfOperStatusUp || !a->FirstGatewayAddress)
			continue;
		for (auto *u = a->FirstUnicastAddress; u; u = u->Next) {
			const auto *ip = reinterpret_cast<const sockaddr_in *>(u->Address.lpSockaddr);
			const unsigned char *b = reinterpret_cast<const unsigned char *>(&ip->sin_addr);
			const bool home = (b[0] == 192 && b[1] == 168) || b[0] == 10 ||
					  (b[0] == 172 && b[1] >= 16 && b[1] <= 31);
			if (!home)
				continue;
			if (!list.empty())
				list += ", ";
			list += std::to_string(b[0]) + "." + std::to_string(b[1]) + "." + std::to_string(b[2]) + "." +
				std::to_string(b[3]);
		}
	}
	return list;
}
#else
std::string homeAddresses()
{
	return {};
}
#endif
