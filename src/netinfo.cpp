#include "netinfo.h"

#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <ws2tcpip.h>

#include <vector>

#include "util.h"

namespace netinfo {

std::vector<ListenOption> listenOptions() {
    std::vector<ListenOption> out;
    out.push_back({"127.0.0.1", "127.0.0.1（仅本机）"});
    out.push_back({"0.0.0.0", "0.0.0.0（所有网卡）"});

    ULONG size = 16 * 1024;
    std::vector<char> buf(size);
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG rc = GetAdaptersAddresses(AF_INET, flags, nullptr,
                                    (IP_ADAPTER_ADDRESSES*)buf.data(), &size);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        buf.resize(size);
        rc = GetAdaptersAddresses(AF_INET, flags, nullptr, (IP_ADAPTER_ADDRESSES*)buf.data(),
                                  &size);
    }
    if (rc != NO_ERROR) return out;

    for (auto* ad = (IP_ADAPTER_ADDRESSES*)buf.data(); ad; ad = ad->Next) {
        if (ad->OperStatus != IfOperStatusUp) continue;
        if (ad->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        for (auto* ua = ad->FirstUnicastAddress; ua; ua = ua->Next) {
            if (!ua->Address.lpSockaddr || ua->Address.lpSockaddr->sa_family != AF_INET) continue;
            char ip[INET_ADDRSTRLEN] = {};
            auto* sin = (sockaddr_in*)ua->Address.lpSockaddr;
            if (!InetNtopA(AF_INET, &sin->sin_addr, ip, sizeof(ip))) continue;
            std::string addr = ip;
            if (addr.empty() || addr == "0.0.0.0") continue;
            std::string name = ad->FriendlyName ? util::toUtf8(ad->FriendlyName) : "";
            out.push_back({addr, name.empty() ? addr : (addr + "（" + name + "）")});
        }
    }
    return out;
}

}  // namespace netinfo
