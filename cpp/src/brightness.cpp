#include "brightness.h"
#include "config.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>

// ================= dxva2 动态绑定 =================

typedef struct _PHYSICAL_MONITOR_X {
    HANDLE hPhysicalMonitor;
    WCHAR  szPhysicalMonitorDescription[128];
} PHYSICAL_MONITOR_X;

typedef BOOL (WINAPI *PFN_GetNumPhys)(HMONITOR, LPDWORD);
typedef BOOL (WINAPI *PFN_GetPhys)(HMONITOR, DWORD, PHYSICAL_MONITOR_X*);
typedef BOOL (WINAPI *PFN_GetBri)(HANDLE, LPDWORD, LPDWORD, LPDWORD);
typedef BOOL (WINAPI *PFN_SetBri)(HANDLE, DWORD);
typedef BOOL (WINAPI *PFN_DestroyPhys)(HANDLE);
typedef BOOL (WINAPI *PFN_GetCaps)(HANDLE, LPDWORD, LPDWORD);

static PFN_GetNumPhys  pGetNum  = nullptr;
static PFN_GetPhys     pGetPhys = nullptr;
static PFN_GetBri      pGetBri  = nullptr;
static PFN_SetBri      pSetBri  = nullptr;
static PFN_DestroyPhys pDestroy = nullptr;
static PFN_GetCaps     pGetCaps = nullptr;

// MC_CAPS_BRIGHTNESS：显示器固件声明支持亮度控制
#define MC_CAPS_BRIGHTNESS_FLAG 0x00000002

static bool BindDxva2() {
    if (pGetNum) return true;
    HMODULE h = LoadLibraryW(L"dxva2.dll");
    if (!h) return false;
    pGetNum  = (PFN_GetNumPhys) GetProcAddress(h, "GetNumberOfPhysicalMonitorsFromHMONITOR");
    pGetPhys = (PFN_GetPhys)    GetProcAddress(h, "GetPhysicalMonitorsFromHMONITOR");
    pGetBri  = (PFN_GetBri)     GetProcAddress(h, "GetMonitorBrightness");
    pSetBri  = (PFN_SetBri)     GetProcAddress(h, "SetMonitorBrightness");
    pDestroy = (PFN_DestroyPhys)GetProcAddress(h, "DestroyPhysicalMonitor");
    pGetCaps = (PFN_GetCaps)    GetProcAddress(h, "GetMonitorCapabilities");
    return pGetNum && pGetPhys && pGetBri && pSetBri && pDestroy;
}

// ================= 枚举回调 =================

static Dxva2Brightness* g_cur = nullptr;
static int g_monIdx = 0;

BOOL CALLBACK EnumMonProc(HMONITOR hMon, HDC, LPRECT, LPARAM) {
    if (!g_cur) return FALSE;
    int cur = g_monIdx++;
    DWORD n = 0;
    if (!pGetNum(hMon, &n) || n == 0) return TRUE;

    std::vector<PHYSICAL_MONITOR_X> arr(n);
    if (!pGetPhys(hMon, n, arr.data())) return TRUE;

    for (DWORD i = 0; i < n; ++i) {
        // 只有固件声明支持亮度控制（MC_CAPS_BRIGHTNESS）才纳入。
        // 笔记本内屏走 eDP，GetMonitorCapabilities 会失败，但 GetMonitorBrightness
        // 仍返回假成功（读的是寄存器影子值），必须靠这个位挡掉，否则内屏永远调不动。
        DWORD caps = 0, colorT = 0;
        BOOL capsOk = pGetCaps ? pGetCaps(arr[i].hPhysicalMonitor, &caps, &colorT) : FALSE;
        if (!capsOk || !(caps & MC_CAPS_BRIGHTNESS_FLAG)) {
            pDestroy(arr[i].hPhysicalMonitor);
            continue;
        }

        DWORD mn = 0, cv = 0, mx = 0;
        BOOL ok = pGetBri(arr[i].hPhysicalMonitor, &mn, &cv, &mx);
        if (ok && mx > mn) {
            Dxva2Brightness::Entry e;
            e.h = arr[i].hPhysicalMonitor;
            e.monitorIndex = cur;
            e.physIndex = (int)i;
            e.minV = (int)mn;
            e.maxV = (int)mx;
            e.cur = (int)cv;
            e.orig = -1;
            g_cur->_entries.push_back(e);
        } else {
            pDestroy(arr[i].hPhysicalMonitor);
        }
    }
    return TRUE;
}

// ================= Dxva2Brightness =================

Dxva2Brightness::Dxva2Brightness() { Load(); }

Dxva2Brightness::~Dxva2Brightness() {
    RestoreAll();
    Release();
}

void Dxva2Brightness::Load() {
    _entries.clear();
    if (!BindDxva2()) { _ok = false; return; }
    g_cur = this;
    g_monIdx = 0;
    EnumDisplayMonitors(nullptr, nullptr, EnumMonProc, 0);
    g_cur = nullptr;
    _ok = !_entries.empty();
}

void Dxva2Brightness::Release() {
    for (auto& e : _entries) {
        if (e.h && pDestroy) pDestroy(e.h);
        e.h = nullptr;
    }
    _entries.clear();
    _ok = false;
}

bool Dxva2Brightness::ReadEntry(Entry& e) {
    DWORD mn = 0, cv = 0, mx = 0;
    if (!pGetBri(e.h, &mn, &cv, &mx)) return false;
    e.minV = (int)mn;
    e.maxV = (int)mx;
    e.cur = (int)cv;
    return true;
}

bool Dxva2Brightness::WriteEntry(Entry& e, int hwValue) {
    if (!pSetBri(e.h, (DWORD)hwValue)) return false;
    e.cur = hwValue;
    return true;
}

std::vector<MonitorBrightness> Dxva2Brightness::Enumerate() {
    std::vector<MonitorBrightness> out;
    for (auto& e : _entries) {
        MonitorBrightness mb;
        mb.monitorIndex = e.monitorIndex;
        mb.physIndex = e.physIndex;
        mb.supported = true;
        if (ReadEntry(e)) {
            mb.minV = e.minV;
            mb.maxV = e.maxV;
            mb.curV = e.cur;
            mb.percent = (e.maxV > e.minV)
                ? (int)(((long)e.cur - e.minV) * 100 / (e.maxV - e.minV)) : -1;
        }
        out.push_back(mb);
    }
    return out;
}

int Dxva2Brightness::Get(int monitorIndex) {
    for (auto& e : _entries) {
        if (monitorIndex >= 0 && e.monitorIndex != monitorIndex) continue;
        if (!ReadEntry(e)) continue;
        if (e.maxV <= e.minV) continue;
        return (int)(((long)e.cur - e.minV) * 100 / (e.maxV - e.minV));
    }
    return -1;
}

bool Dxva2Brightness::Set(int monitorIndex, int percent) {
    percent = ClampBrightness(percent);
    bool any = false;
    bool ok = true;
    for (auto& e : _entries) {
        if (monitorIndex >= 0 && e.monitorIndex != monitorIndex) continue;
        if (e.maxV <= e.minV) continue;

        // 首次改动前记录原始值（供恢复）
        if (e.orig < 0) {
            DWORD mn = 0, cv = 0, mx = 0;
            if (pGetBri(e.h, &mn, &cv, &mx)) e.orig = (int)cv;
        }

        int hw = e.minV + (int)(((long)(e.maxV - e.minV) * percent) / 100);
        if (hw < e.minV) hw = e.minV;
        if (hw > e.maxV) hw = e.maxV;

        if (WriteEntry(e, hw)) any = true;
        else ok = false;
    }
    return any && ok;
}

bool Dxva2Brightness::AnySupported() { return !_entries.empty(); }

void Dxva2Brightness::RestoreAll() {
    for (auto& e : _entries) {
        if (e.orig >= 0 && e.h) WriteEntry(e, e.orig);
        e.orig = -1;
    }
}

// ================= WmiBrightness =================

WmiBrightness::WmiBrightness() { Init(); }

WmiBrightness::~WmiBrightness() { Release(); }

bool WmiBrightness::Init() {
    if (!_ok) {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (hr == S_OK || hr == S_FALSE) _coInit = true;
        else if (hr != RPC_E_CHANGED_MODE) return false;   // 已被别处以 STA 初始化也算可用

        IWbemLocator* loc = nullptr;
        hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                              IID_IWbemLocator, (void**)&loc);
        if (FAILED(hr) || !loc) return false;

        BSTR ns = SysAllocString(L"ROOT\\WMI");
        hr = loc->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &_svc);
        SysFreeString(ns);
        loc->Release();
        if (FAILED(hr) || !_svc) { _svc = nullptr; return false; }

        CoSetProxyBlanket(_svc, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                          RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE,
                          nullptr, EOAC_NONE);
        _ok = true;
    }

    // 探测是否存在内屏
    if (!_hasInternal && _svc) {
        IEnumWbemClassObject* en = nullptr;
        BSTR q = SysAllocString(L"SELECT * FROM WmiMonitorBrightnessMethods");
        HRESULT hr = _svc->ExecQuery(SysAllocString(L"WQL"), q,
            WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &en);
        SysFreeString(q);
        if (SUCCEEDED(hr) && en) {
            IWbemClassObject* obj = nullptr;
            ULONG ret = 0;
            if (en->Next(500, 1, &obj, &ret) == S_OK && ret == 1) {
                _hasInternal = true;
                obj->Release();
            }
            en->Release();
        }
    }
    return _ok && _hasInternal;
}

void WmiBrightness::Release() {
    if (_svc) { _svc->Release(); _svc = nullptr; }
    if (_coInit) { CoUninitialize(); _coInit = false; }
    _ok = false;
}

int WmiBrightness::ReadInternal() {
    if (!_svc) return -1;
    IEnumWbemClassObject* en = nullptr;
    BSTR q = SysAllocString(L"SELECT CurrentBrightness FROM WmiMonitorBrightness");
    HRESULT hr = _svc->ExecQuery(SysAllocString(L"WQL"), q,
        WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &en);
    SysFreeString(q);
    if (FAILED(hr) || !en) return -1;

    int val = -1;
    IWbemClassObject* obj = nullptr;
    ULONG ret = 0;
    if (en->Next(WBEM_INFINITE, 1, &obj, &ret) == S_OK && ret == 1) {
        VARIANT v; VariantInit(&v);
        if (SUCCEEDED(obj->Get(L"CurrentBrightness", 0, &v, nullptr, nullptr))) {
            // 注意：这个属性是 VT_UI1，不是 VT_I4
            if (v.vt == VT_UI1)      val = (int)v.bVal;
            else if (v.vt == VT_I4)  val = v.lVal;
            else if (v.vt == VT_UI2) val = (int)v.uiVal;
        }
        VariantClear(&v);
        obj->Release();
    }
    en->Release();
    return val;
}

bool WmiBrightness::WriteInternal(int percent) {
    if (!_svc) return false;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    IWbemClassObject* cls = nullptr;
    if (FAILED(_svc->GetObject(L"WmiMonitorBrightnessMethods", 0, nullptr, &cls, nullptr)) || !cls)
        return false;

    IWbemClassObject* inSig = nullptr;
    cls->GetMethod(L"WmiSetBrightness", 0, &inSig, nullptr);
    cls->Release();
    if (!inSig) return false;

    IEnumWbemClassObject* en = nullptr;
    BSTR q = SysAllocString(L"SELECT * FROM WmiMonitorBrightnessMethods");
    HRESULT hr = _svc->ExecQuery(SysAllocString(L"WQL"), q,
        WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &en);
    SysFreeString(q);
    if (FAILED(hr) || !en) { inSig->Release(); return false; }

    bool any = false;
    IWbemClassObject* obj = nullptr;
    ULONG ret = 0;
    while (en->Next(500, 1, &obj, &ret) == S_OK && ret == 1) {
        VARIANT pv; VariantInit(&pv);
        if (SUCCEEDED(obj->Get(L"__PATH", 0, &pv, nullptr, nullptr)) && pv.vt == VT_BSTR) {
            IWbemClassObject* inParams = nullptr;
            if (SUCCEEDED(inSig->SpawnInstance(0, &inParams)) && inParams) {
                VARIANT v; VariantInit(&v);
                v.vt = VT_I4;
                v.lVal = 1;
                inParams->Put(L"Timeout", 0, &v, 0);
                v.lVal = percent;
                inParams->Put(L"Brightness", 0, &v, 0);
                hr = _svc->ExecMethod(pv.bstrVal, L"WmiSetBrightness", 0, nullptr,
                                      inParams, nullptr, nullptr);
                if (SUCCEEDED(hr)) any = true;
                inParams->Release();
            }
        }
        VariantClear(&pv);
        obj->Release();
    }
    en->Release();
    inSig->Release();
    return any;
}

std::vector<MonitorBrightness> WmiBrightness::Enumerate() {
    std::vector<MonitorBrightness> out;
    Init();
    if (!_hasInternal) return out;
    MonitorBrightness m;
    m.monitorIndex = 0;
    m.physIndex = 0;
    m.supported = true;
    m.minV = 0;
    m.maxV = 100;
    m.curV = ReadInternal();
    m.percent = m.curV;
    out.push_back(m);
    return out;
}

int WmiBrightness::Get(int) {
    Init();
    if (!_hasInternal) return -1;
    return ReadInternal();
}

bool WmiBrightness::Set(int, int percent) {
    Init();
    if (!_hasInternal) return false;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    if (_orig < 0) {
        int cur = ReadInternal();
        if (cur >= 0) _orig = cur;
    }
    if (!WriteInternal(percent)) return false;
    _cur = percent;
    return true;
}

bool WmiBrightness::AnySupported() {
    Init();
    return _hasInternal;
}

void WmiBrightness::RestoreAll() {
    if (_orig >= 0 && _hasInternal) WriteInternal(_orig);
    _orig = -1;
    _cur = -1;
}

// ================= CompositeBrightness =================

CompositeBrightness::CompositeBrightness() {
    // 内屏：WMI 通道（唯一可靠）
    WmiBrightness* w = new WmiBrightness();
    if (w->AnySupported()) _wmi = w; else delete w;

    // 外接屏：DDC 通道。内屏不响应 DDC，会被 MC_CAPS_BRIGHTNESS 挡掉。
    Dxva2Brightness* d = new Dxva2Brightness();
    _ddcCount = (int)d->Enumerate().size();
    if (_ddcCount > 0) _ddc = d; else delete d;
}

CompositeBrightness::~CompositeBrightness() {
    RestoreAll();
    if (_wmi) { delete _wmi; _wmi = nullptr; }
    if (_ddc) { delete _ddc; _ddc = nullptr; }
}

std::vector<MonitorBrightness> CompositeBrightness::Enumerate() {
    std::vector<MonitorBrightness> out;
    if (_wmi) {
        auto v = _wmi->Enumerate();
        for (auto& m : v) { m.monitorIndex = 0; out.push_back(m); }
    }
    if (_ddc) {
        auto v = _ddc->Enumerate();
        for (auto& m : v) { m.monitorIndex = (int)out.size(); out.push_back(m); }
    }
    return out;
}

int CompositeBrightness::Get(int monitorIndex) {
    if (monitorIndex < 0) {
        if (_lastPct >= 0) return _lastPct;
        if (_wmi) return _wmi->Get(-1);
        if (_ddc) return _ddc->Get(-1);
        return -1;
    }
    if (monitorIndex == 0 && _wmi) return _wmi->Get(-1);
    if (_ddc) return _ddc->Get(monitorIndex - (_wmi ? 1 : 0));
    return -1;
}

bool CompositeBrightness::Set(int monitorIndex, int percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    bool any = false;
    if (monitorIndex < 0) {
        // -1 = 所有屏，一次性全部下发（内屏与外屏同一百分比）
        if (_wmi && _wmi->Set(-1, percent)) any = true;
        if (_ddc && _ddc->Set(-1, percent)) any = true;
    } else if (monitorIndex == 0 && _wmi) {
        any = _wmi->Set(-1, percent);
    } else if (_ddc) {
        any = _ddc->Set(monitorIndex - (_wmi ? 1 : 0), percent);
    }
    if (any) _lastPct = percent;
    return any;
}

bool CompositeBrightness::AnySupported() {
    return (_wmi != nullptr) || (_ddcCount > 0);
}

void CompositeBrightness::RestoreAll() {
    if (_wmi) _wmi->RestoreAll();
    if (_ddc) _ddc->RestoreAll();
    _lastPct = -1;
}

// ================= FakeBrightness =================

FakeBrightness::FakeBrightness(int initial, int monitors) {
    for (int i = 0; i < monitors; ++i) {
        _vals.push_back(initial);
        _orig.push_back(initial);
    }
}

std::vector<MonitorBrightness> FakeBrightness::Enumerate() {
    std::vector<MonitorBrightness> out;
    for (size_t i = 0; i < _vals.size(); ++i) {
        MonitorBrightness mb;
        mb.monitorIndex = (int)i;
        mb.physIndex = 0;
        mb.supported = true;
        mb.minV = 0;
        mb.maxV = 100;
        mb.curV = _vals[i];
        mb.percent = _vals[i];
        out.push_back(mb);
    }
    return out;
}

int FakeBrightness::Get(int monitorIndex) {
    if (monitorIndex < 0) return _vals.empty() ? -1 : _vals[0];
    if (monitorIndex >= (int)_vals.size()) return -1;
    return _vals[monitorIndex];
}

bool FakeBrightness::Set(int monitorIndex, int percent) {
    if (FailNext) { FailNext = false; return false; }
    percent = ClampBrightness(percent);
    bool any = false;
    for (size_t i = 0; i < _vals.size(); ++i) {
        if (monitorIndex >= 0 && (int)i != monitorIndex) continue;
        _vals[i] = percent;
        any = true;
    }
    if (any) ++Writes;
    return any;
}

bool FakeBrightness::AnySupported() { return !_vals.empty(); }

void FakeBrightness::RestoreAll() {
    for (size_t i = 0; i < _vals.size(); ++i) _vals[i] = _orig[i];
}

// ================= 恢复点文件 =================

std::wstring BrightnessRestoreFile::Path() {
    return ConfigStore::DirPath() + L"\\brightness.txt";
}

bool BrightnessRestoreFile::Write(const std::vector<std::pair<int,int>>& items) {
    std::string s;
    for (auto& it : items) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%d %d\n", it.first, it.second);
        s += buf;
    }
    std::wstring p = Path();
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wr = 0;
    BOOL ok = WriteFile(h, s.data(), (DWORD)s.size(), &wr, nullptr);
    CloseHandle(h);
    return ok == TRUE && wr == s.size();
}

std::vector<std::pair<int,int>> BrightnessRestoreFile::Read() {
    std::vector<std::pair<int,int>> out;
    std::wstring p = Path();
    HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return out;
    char buf[2048] = {0};
    DWORD rd = 0;
    ReadFile(h, buf, sizeof(buf) - 1, &rd, nullptr);
    CloseHandle(h);
    buf[rd] = 0;

    const char* p2 = buf;
    while (*p2) {
        int idx = 0, val = 0;
        if (sscanf(p2, "%d %d", &idx, &val) == 2) out.push_back({ idx, val });
        const char* nl = strchr(p2, '\n');
        if (!nl) break;
        p2 = nl + 1;
    }
    return out;
}

void BrightnessRestoreFile::Clear() {
    DeleteFileW(Path().c_str());
}
