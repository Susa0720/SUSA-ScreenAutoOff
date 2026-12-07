#include "autostart.h"

#include <windows.h>
#include <string>

namespace AutoStart {

static const wchar_t* kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* kValueName = L"ScreenAutoOff";

bool IsEnabled() {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS)
        return false;

    wchar_t buf[MAX_PATH * 2] = {0};
    DWORD cb = sizeof(buf) - sizeof(wchar_t);
    DWORD type = 0;
    LONG r = RegQueryValueExW(k, kValueName, nullptr, &type, (LPBYTE)buf, &cb);
    RegCloseKey(k);
    return (r == ERROR_SUCCESS && type == REG_SZ);
}

bool SetEnabled(bool on) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0,
                        KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return false;

    bool ok = false;
    if (on) {
        wchar_t exe[MAX_PATH] = {0};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring cmd = L"\"";
        cmd += exe;
        cmd += L"\" --startup";

        ok = (RegSetValueExW(k, kValueName, 0, REG_SZ,
                             (const BYTE*)cmd.c_str(),
                             (DWORD)((cmd.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
    } else {
        LONG r = RegDeleteValueW(k, kValueName);
        ok = (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND);
    }

    RegCloseKey(k);
    return ok;
}

void RefreshPathIfEnabled() {
    // 幂等：开着就按当前 exe 位置重写一遍，防止挪动 exe 后注册表还指向旧路径
    if (IsEnabled()) SetEnabled(true);
}

}  // namespace AutoStart