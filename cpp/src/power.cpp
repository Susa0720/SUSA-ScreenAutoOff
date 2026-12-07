#include "power.h"
#include <windows.h>
#include <powrprof.h>

#pragma comment(lib, "powrprof.lib")

// {7516b95f-f776-4464-8c53-06167f40cc99}  SUB_VIDEO
static const GUID SUB_VIDEO =
    {0x7516b95f, 0xf776, 0x4464, {0x8c, 0x53, 0x06, 0x16, 0x7f, 0x40, 0xcc, 0x99}};
// {3c0bc021-c8a8-4e07-a973-6b14cbcb2b7e}  VIDEOIDLE
static const GUID VIDEOIDLE =
    {0x3c0bc021, 0xc8a8, 0x4e07, {0xa9, 0x73, 0x6b, 0x14, 0xcb, 0xcb, 0x2b, 0x7e}};

int SystemPower::GetMonitorTimeoutSeconds() {
    GUID* scheme = nullptr;
    if (PowerGetActiveScheme(nullptr, &scheme) != ERROR_SUCCESS || !scheme) return -1;

    DWORD type = 0;
    DWORD size = sizeof(DWORD);
    DWORD value = 0;
    DWORD rc = PowerReadACValue(nullptr, scheme, &SUB_VIDEO, &VIDEOIDLE,
                                &type, (LPBYTE)&value, &size);
    LocalFree(scheme);
    if (rc != ERROR_SUCCESS) return -1;
    return (int)value;
}

bool SystemPower::SetMonitorTimeoutSeconds(int seconds) {
    GUID* scheme = nullptr;
    if (PowerGetActiveScheme(nullptr, &scheme) != ERROR_SUCCESS || !scheme) return false;

    if (seconds < 0) seconds = 0;
    DWORD rc = PowerWriteACValueIndex(nullptr, scheme, &SUB_VIDEO, &VIDEOIDLE, (DWORD)seconds);
    if (rc != ERROR_SUCCESS) { LocalFree(scheme); return false; }

    // 必须重新激活方案，否则新值不落地
    rc = PowerSetActiveScheme(nullptr, scheme);
    LocalFree(scheme);
    return rc == ERROR_SUCCESS;
}
