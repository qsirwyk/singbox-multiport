#include "startup.h"

#include <string>

namespace startup {

namespace {

constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kValueName[] = L"singbox-multiport-gui";
constexpr DWORD kMaxCommandLength = 260;

LSTATUS currentCommand(std::wstring& command) {
    wchar_t path[kMaxCommandLength + 1];
    const DWORD length = GetModuleFileNameW(nullptr, path, kMaxCommandLength + 1);
    if (!length) return GetLastError();
    if (length >= kMaxCommandLength + 1) return ERROR_FILENAME_EXCED_RANGE;

    command = L"\"" + std::wstring(path, length) + L"\" --hidden";
    return command.size() <= kMaxCommandLength ? ERROR_SUCCESS : ERROR_FILENAME_EXCED_RANGE;
}

}  // namespace

LSTATUS read(Registration& registration) {
    wchar_t value[kMaxCommandLength + 1] = {};
    DWORD bytes = sizeof(value);
    const LSTATUS result = RegGetValueW(HKEY_CURRENT_USER, kRunKey, kValueName, RRF_RT_REG_SZ,
                                      nullptr, value, &bytes);
    if (result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND) {
        registration = Registration::None;
        return ERROR_SUCCESS;
    }
    if (result == ERROR_MORE_DATA || result == ERROR_UNSUPPORTED_TYPE) {
        registration = Registration::OtherCommand;
        return ERROR_SUCCESS;
    }
    if (result != ERROR_SUCCESS) return result;

    std::wstring command;
    const bool matches = currentCommand(command) == ERROR_SUCCESS &&
                         CompareStringOrdinal(value, -1, command.c_str(), -1, TRUE) == CSTR_EQUAL;
    registration = matches ? Registration::CurrentExe : Registration::OtherCommand;
    return ERROR_SUCCESS;
}

LSTATUS setEnabled(bool enabled) {
    if (!enabled) {
        const LSTATUS result = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kValueName);
        return result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND ? ERROR_SUCCESS
                                                                               : result;
    }

    std::wstring command;
    LSTATUS result = currentCommand(command);
    if (result != ERROR_SUCCESS) return result;

    HKEY key = nullptr;
    result = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                             KEY_SET_VALUE, nullptr, &key, nullptr);
    if (result != ERROR_SUCCESS) return result;
    const DWORD bytes = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
    result = RegSetValueExW(key, kValueName, 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(command.c_str()), bytes);
    RegCloseKey(key);
    return result;
}

}  // namespace startup
