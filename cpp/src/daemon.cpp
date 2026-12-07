#include "daemon.h"

#include <windows.h>
#include <shellapi.h>
#include <string>

#include "config.h"
#include "engine.h"
#include "power.h"

namespace {

const wchar_t* kDaemonClass = L"ScreenAutoOffDaemon";
const wchar_t* kDaemonMutex = L"Local\\ScreenAutoOff.Daemon";
const wchar_t* kQuitEvent   = L"Local\\ScreenAutoOff.Quit";

const UINT_PTR TID_TICK  = 11;
const UINT     WM_TRAY   = WM_APP + 20;
const int      ID_SETTINGS = 41001;
const int      ID_EXIT     = 41002;

NOTIFYICONDATAW g_nid = {};
Engine*         g_engine = nullptr;
FILETIME        g_cfgTime = {};
HICON           g_icon = nullptr;
HINSTANCE       g_inst = nullptr;

std::wstring ExePath() {
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return buf;
}

FILETIME CfgFileTime() {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    FILETIME zero = {};
    if (GetFileAttributesExW(ConfigStore::FilePath().c_str(), GetFileExInfoStandard, &fad))
        return fad.ftLastWriteTime;
    return zero;
}

void AddTrayIcon(HWND h) {
    g_nid = {};
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = h;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = g_icon;
    lstrcpynW(g_nid.szTip, L"灯！光！管！制！", 128);
    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

void ShowTrayMenu(HWND h) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, ID_SETTINGS, L"打开设置");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_EXIT, L"退出");
    SetMenuDefaultItem(menu, ID_SETTINGS, FALSE);

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(h);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, h, nullptr);
    DestroyMenu(menu);
    PostMessageW(h, WM_NULL, 0, 0);
}

LRESULT CALLBACK DaemonProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER:
        if (wp == TID_TICK && g_engine) {
            // 设置进程存盘后，这里按文件时间戳重载，不需要额外 IPC
            FILETIME t = CfgFileTime();
            if (CompareFileTime(&t, &g_cfgTime) != 0) {
                g_cfgTime = t;
                g_engine->SetConfig(ConfigStore::Load());
            }
            g_engine->Tick();
        }
        return 0;

    case WM_TRAY:
        if (LOWORD(lp) == WM_LBUTTONDBLCLK || LOWORD(lp) == WM_LBUTTONUP) {
            StartSettingsProcess();
            return 0;
        }
        if (LOWORD(lp) == WM_RBUTTONUP) {
            ShowTrayMenu(h);
            return 0;
        }
        return 0;

    case WM_COMMAND:
        if (LOWORD(wp) == ID_SETTINGS) { StartSettingsProcess(); return 0; }
        if (LOWORD(wp) == ID_EXIT)     { DestroyWindow(h); return 0; }
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

}  // namespace

bool IsDaemonRunning() {
    HANDLE m = CreateMutexW(nullptr, TRUE, kDaemonMutex);
    if (!m) return false;
    bool exists = (GetLastError() == ERROR_ALREADY_EXISTS);
    if (!exists) ReleaseMutex(m);
    CloseHandle(m);
    return exists;
}

bool StartSettingsProcess() {
    std::wstring cmd = L"\"" + ExePath() + L"\" --settings";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0,
                             nullptr, nullptr, &si, &pi);
    if (!ok) return false;
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return true;
}

void RequestDaemonQuit() {
    HANDLE e = OpenEventW(EVENT_MODIFY_STATE, FALSE, kQuitEvent);
    if (e) { SetEvent(e); CloseHandle(e); }
}

int RunDaemon() {
    HANDLE mutex = CreateMutexW(nullptr, TRUE, kDaemonMutex);
    if (!mutex) return 0;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        return 0;   // 已有守护在跑
    }

    g_inst = GetModuleHandleW(nullptr);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DaemonProc;
    wc.hInstance = g_inst;
    wc.lpszClassName = kDaemonClass;
    RegisterClassExW(&wc);

    // message-only 窗口：收托盘消息、跑定时器，不占任务栏
    HWND h = CreateWindowExW(0, kDaemonClass, L"", 0, 0, 0, 0, 0,
                             HWND_MESSAGE, nullptr, g_inst, nullptr);
    if (!h) { CloseHandle(mutex); return 1; }

    g_icon = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(101), IMAGE_ICON,
                               GetSystemMetrics(SM_CXSMICON),
                               GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!g_icon) g_icon = LoadIconW(nullptr, IDI_APPLICATION);

    Config cfg = ConfigStore::Load();
    g_cfgTime = CfgFileTime();

    SystemPower power;
    Engine engine(cfg, &power);
    g_engine = &engine;
    engine.RecoverFromCrash();   // 上次异常退出先把系统值还回去
    engine.Start();

    AddTrayIcon(h);
    SetTimer(h, TID_TICK, 1000, nullptr);

    HANDLE quitEvent = CreateEventW(nullptr, TRUE, FALSE, kQuitEvent);

    MSG msg;
    for (;;) {
        DWORD wait = MsgWaitForMultipleObjects(1, &quitEvent, FALSE, INFINITE, QS_ALLINPUT);
        if (wait == WAIT_OBJECT_0) break;          // 收到退出请求
        if (wait != WAIT_OBJECT_0 + 1) break;

        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) goto done;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

done:
    KillTimer(h, TID_TICK);
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    engine.Stop();               // 还原系统超时
    g_engine = nullptr;
    if (quitEvent) CloseHandle(quitEvent);
    if (mutex) { ReleaseMutex(mutex); CloseHandle(mutex); }
    return 0;
}
