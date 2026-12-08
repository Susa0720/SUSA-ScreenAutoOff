#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <cstdio>
#include <string>

#include "autostart.h"
#include "config.h"
#include "daemon.h"
#include "engine.h"
#include "power.h"
#include "scheduler.h"
#include "theme.h"
#include "ui_main.h"

using namespace Gdiplus;

namespace {

ULONG_PTR g_gdiToken = 0;

void InitGdiPlus() {
    GdiplusStartupInput in;
    GdiplusStartup(&g_gdiToken, &in, nullptr);
}
void ShutdownGdiPlus() {
    if (g_gdiToken) { GdiplusShutdown(g_gdiToken); g_gdiToken = 0; }
}

float GetDpiScale() {
    HDC hdc = GetDC(nullptr);
    int dpi = GetDeviceCaps(hdc, LOGPIXELSX);
    ReleaseDC(nullptr, hdc);
    if (dpi <= 0) dpi = 96;
    return (float)dpi / 96.f;
}

bool HasArg(const std::wstring& s, const wchar_t* k) {
    return s.find(k) != std::wstring::npos;
}

int RunSelfTest() {
    SystemPower power;
    int sec = power.GetMonitorTimeoutSeconds();
    if (sec == 0) {
        wprintf(L"MONITOR_TIMEOUT_SECONDS=0\nNEVER_OFF\n");
    } else if (sec < 0) {
        wprintf(L"MONITOR_TIMEOUT_SECONDS=-1\nUNKNOWN\n");
    } else {
        wprintf(L"MONITOR_TIMEOUT_SECONDS=%d\n", sec);
    }
    return 0;
}

// 首次运行：按预设登记开机自启，并把预设落盘（之后 runAtStartup 以注册表为准）
static void FirstRunInit(Config& cfg) {
    if (!cfg.firstRun) return;
    if (cfg.runAtStartup) AutoStart::SetEnabled(true);
    cfg.firstRun = false;
    ConfigStore::Save(cfg);
}

// 设置窗口进程：只读写配置，不碰引擎、不碰系统超时
int RunSettings() {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\ScreenAutoOff.Settings");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        // 已经有设置窗口：把它调到前面
        HWND old = FindWindowW(L"ScreenAutoOffMain", nullptr);
        if (old) {
            ShowWindow(old, SW_SHOW);
            SetForegroundWindow(old);
        }
        CloseHandle(mutex);
        return 0;
    }

    InitGdiPlus();
    Theme::g_scale = GetDpiScale();

    Config cfg = ConfigStore::Load();

    MainWindow::Register();
    MainWindow* win = MainWindow::Create(&cfg, nullptr);   // 无引擎
    if (!win) {
        ShutdownGdiPlus();
        if (mutex) { ReleaseMutex(mutex); CloseHandle(mutex); }
        return 1;
    }

    win->ReCenter();
    ShowWindow(win->Hwnd(), SW_SHOW);
    UpdateWindow(win->Hwnd());

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    ShutdownGdiPlus();
    if (mutex) { ReleaseMutex(mutex); CloseHandle(mutex); }
    return 0;
}

// 首次运行在桌面放一个快捷方式（只做一次，删了不会又冒出来）
void CreateDesktopShortcutOnce() {
    std::wstring dir = ConfigStore::DirPath();
    std::wstring flag = dir + L"\\.shortcut";
    if (GetFileAttributesW(flag.c_str()) != INVALID_FILE_ATTRIBUTES) return;

    PWSTR desktop = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop))) return;

    wchar_t exe[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);

    std::wstring lnk = std::wstring(desktop) + L"\\灯！光！管！制！.lnk";
    CoTaskMemFree(desktop);

    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool needUninit = SUCCEEDED(hrCo);

    IShellLinkW* sl = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_IShellLinkW, (void**)&sl)) && sl) {
        sl->SetPath(exe);
        sl->SetArguments(L"");
        sl->SetDescription(L"用于显示器自动息屏的控制面板");
        sl->SetIconLocation(exe, 0);

        wchar_t wd[MAX_PATH] = {0};
        wcscpy_s(wd, exe);
        wchar_t* p = wcsrchr(wd, L'\\');
        if (p) *p = 0;
        sl->SetWorkingDirectory(wd);

        IPersistFile* pf = nullptr;
        if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf)) && pf) {
            pf->Save(lnk.c_str(), TRUE);
            pf->Release();
        }
        sl->Release();

        // 成功才落标记，失败下次启动还会再试
        if (GetFileAttributesW(lnk.c_str()) != INVALID_FILE_ATTRIBUTES) {
            CreateDirectoryW(dir.c_str(), nullptr);
            HANDLE h = CreateFileW(flag.c_str(), GENERIC_WRITE, 0, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        }
    }

    if (needUninit) CoUninitialize();
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE hinst, HINSTANCE, LPWSTR lpCmdLine, int) {
    SetProcessDPIAware();
    AttachConsole(ATTACH_PARENT_PROCESS);

    std::wstring args = lpCmdLine ? lpCmdLine : L"";

    if (HasArg(args, L"--selftest")) {
        int rc = RunSelfTest();
        FreeConsole();
        return rc;
    }

    // 设置窗口进程
    if (HasArg(args, L"--settings")) {
        int rc = RunSettings();
        FreeConsole();
        return rc;
    }

    // 守护进程本体
    if (HasArg(args, L"--daemon")) {
        int rc = RunDaemon();
        FreeConsole();
        return rc;
    }

    // 开机自启：起守护；静默启动关掉时把设置窗口一并弹出来
    if (HasArg(args, L"--startup")) {
        if (IsDaemonRunning()) { FreeConsole(); return 0; }
        Config cfg = ConfigStore::Load();
        FirstRunInit(cfg);
        if (!cfg.silentStart) StartSettingsProcess();
        int rc = RunDaemon();
        FreeConsole();
        return rc;
    }

    // 双击：守护没跑就先起守护，然后打开设置窗口
    if (IsDaemonRunning()) {
        StartSettingsProcess();
        FreeConsole();
        return 0;
    }
    {
        // 首次运行就按预设把开机自启登记上，并把预设落盘（之后以注册表为准，用户关掉不会被强行打开）
        Config cfg = ConfigStore::Load();
        FirstRunInit(cfg);
    }
    CreateDesktopShortcutOnce();
    StartSettingsProcess();
    int rc = RunDaemon();
    FreeConsole();
    return rc;
}
