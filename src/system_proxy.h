#pragma once

#include <string>

namespace system_proxy {

struct Settings {
    unsigned long flags = 0;
    std::wstring server, bypass, script;

    bool operator==(const Settings& other) const {
        return flags == other.flags && server == other.server &&
               bypass == other.bypass && script == other.script;
    }
};

unsigned long read(Settings& settings);
unsigned long write(const Settings& settings);
Settings direct();
Settings local(const std::string& listen, int port);
bool isEnabledFor(const std::wstring& server);

}  // namespace system_proxy
