#include "hotkey.h"

#include <windows.h>

#include <cctype>
#include <cstdlib>
#include <vector>

#include "util.h"

namespace hotkey {

bool parse(const std::string& spec, unsigned& mods, unsigned& vk) {
    mods = 0;
    vk = 0;
    std::string s = util::trim(spec);
    if (s.empty()) return false;

    for (const std::string& rawPart : util::split(s, '+')) {
        std::string p = util::lower(util::trim(rawPart));
        if (p.empty()) continue;
        if (p == "ctrl" || p == "control") {
            mods |= MOD_CONTROL;
            continue;
        }
        if (p == "alt") {
            mods |= MOD_ALT;
            continue;
        }
        if (p == "shift") {
            mods |= MOD_SHIFT;
            continue;
        }
        if (p == "win" || p == "super") {
            mods |= MOD_WIN;
            continue;
        }

        if (p == "home") vk = VK_HOME;
        else if (p == "end") vk = VK_END;
        else if (p == "insert" || p == "ins") vk = VK_INSERT;
        else if (p == "delete" || p == "del") vk = VK_DELETE;
        else if (p == "pageup" || p == "pgup") vk = VK_PRIOR;
        else if (p == "pagedown" || p == "pgdn") vk = VK_NEXT;
        else if (p == "space") vk = VK_SPACE;
        else if (p == "esc" || p == "escape") vk = VK_ESCAPE;
        else if (p == "tab") vk = VK_TAB;
        else if (p == "up") vk = VK_UP;
        else if (p == "down") vk = VK_DOWN;
        else if (p == "left") vk = VK_LEFT;
        else if (p == "right") vk = VK_RIGHT;
        else if (p == "pause") vk = VK_PAUSE;
        else if (p == "scrolllock") vk = VK_SCROLL;
        else if (p.size() >= 2 && p[0] == 'f' && isdigit((unsigned char)p[1])) {
            int n = atoi(p.c_str() + 1);
            if (n >= 1 && n <= 24) vk = VK_F1 + (unsigned)(n - 1);
        } else if (p.size() == 1) {
            char c = p[0];
            if (c >= 'a' && c <= 'z') vk = (unsigned)(c - 'a' + 'A');
            else if (c >= '0' && c <= '9') vk = (unsigned)c;
        }
    }
    return vk != 0;
}

bool isBareKey(const std::string& spec) {
    unsigned mods = 0, vk = 0;
    if (!parse(spec, mods, vk)) return false;
    return mods == 0;
}

}  // namespace hotkey
