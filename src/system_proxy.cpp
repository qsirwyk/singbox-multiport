#include "system_proxy.h"

#include <winsock2.h>
#include <windows.h>
#include <wininet.h>
#include <ws2tcpip.h>

#include "util.h"

namespace system_proxy {

unsigned long read(Settings& settings) {
    INTERNET_PER_CONN_OPTIONW options[4] = {};
    options[0].dwOption = INTERNET_PER_CONN_FLAGS_UI;
    options[1].dwOption = INTERNET_PER_CONN_PROXY_SERVER;
    options[2].dwOption = INTERNET_PER_CONN_PROXY_BYPASS;
    options[3].dwOption = INTERNET_PER_CONN_AUTOCONFIG_URL;
    INTERNET_PER_CONN_OPTION_LISTW list = {};
    list.dwSize = sizeof(list);
    list.dwOptionCount = 4;
    list.pOptions = options;
    DWORD bytes = sizeof(list);
    const BOOL ok = InternetQueryOptionW(nullptr, INTERNET_OPTION_PER_CONNECTION_OPTION,
                                         &list, &bytes);
    const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
    if (ok) {
        settings.flags = options[0].Value.dwValue;
        settings.server = options[1].Value.pszValue ? options[1].Value.pszValue : L"";
        settings.bypass = options[2].Value.pszValue ? options[2].Value.pszValue : L"";
        settings.script = options[3].Value.pszValue ? options[3].Value.pszValue : L"";
    }
    for (int i = 1; i < 4; ++i)
        if (options[i].Value.pszValue) GlobalFree(options[i].Value.pszValue);
    return error;
}

unsigned long write(const Settings& settings) {
    INTERNET_PER_CONN_OPTIONW options[4] = {};
    options[0].dwOption = INTERNET_PER_CONN_FLAGS;
    options[0].Value.dwValue = settings.flags;
    options[1].dwOption = INTERNET_PER_CONN_PROXY_SERVER;
    options[1].Value.pszValue = const_cast<wchar_t*>(settings.server.c_str());
    options[2].dwOption = INTERNET_PER_CONN_PROXY_BYPASS;
    options[2].Value.pszValue = const_cast<wchar_t*>(settings.bypass.c_str());
    options[3].dwOption = INTERNET_PER_CONN_AUTOCONFIG_URL;
    options[3].Value.pszValue = const_cast<wchar_t*>(settings.script.c_str());
    INTERNET_PER_CONN_OPTION_LISTW list = {};
    list.dwSize = sizeof(list);
    list.dwOptionCount = 4;
    list.pOptions = options;
    if (!InternetSetOptionW(nullptr, INTERNET_OPTION_PER_CONNECTION_OPTION, &list, sizeof(list)))
        return GetLastError();

    InternetSetOptionW(nullptr, INTERNET_OPTION_PROXY_SETTINGS_CHANGED, nullptr, 0);
    InternetSetOptionW(nullptr, INTERNET_OPTION_SETTINGS_CHANGED, nullptr, 0);
    InternetSetOptionW(nullptr, INTERNET_OPTION_REFRESH, nullptr, 0);
    return ERROR_SUCCESS;
}

Settings direct() {
    Settings out;
    out.flags = PROXY_TYPE_DIRECT;
    return out;
}

bool isEnabledFor(const std::wstring& server) {
    Settings current;
    return !server.empty() && read(current) == 0 &&
           (current.flags & PROXY_TYPE_PROXY) && current.server == server;
}

Settings local(const std::string& listen, int port) {
    std::wstring host = util::toWide(listen);
    if (host.empty() || host == L"0.0.0.0") host = L"127.0.0.1";
    if (host == L"::") host = L"::1";
    in_addr ipv4 = {};
    in6_addr ipv6 = {};
    if (InetPtonW(AF_INET6, host.c_str(), &ipv6) == 1) host = L"[" + host + L"]";
    else if (host != L"localhost" && InetPtonW(AF_INET, host.c_str(), &ipv4) != 1) return {};

    Settings out;
    out.flags = PROXY_TYPE_DIRECT | PROXY_TYPE_PROXY;
    out.server = host + L":" + std::to_wstring(port);
    out.bypass = L"<local>;localhost;127.*;[::1]";
    return out;
}

}  // namespace system_proxy
