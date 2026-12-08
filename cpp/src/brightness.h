#pragma once
#include <windows.h>
#include <vector>
#include <string>

// ---- 单个显示器的亮度状态 ----
struct MonitorBrightness {
    int  monitorIndex = 0;   // 第几个 HMONITOR（从 0 开始）
    int  physIndex    = 0;   // 该 HMONITOR 下的第几个物理屏
    bool supported    = false;
    int  minV = 0;
    int  curV = 0;
    int  maxV = 0;
    int  percent = -1;       // 归一化到 0..100，-1 表示不可读
};

// ---- 亮度控制接口 ----
// 所有接口用 monitorIndex 定位显示器：-1 表示"所有支持的屏"。
// 将来要做"单独调某一块屏"，只需在 UI 上传具体索引，接口不用改。
class IBrightness {
public:
    virtual ~IBrightness() {}

    virtual std::vector<MonitorBrightness> Enumerate() = 0;

    // 读某个屏的百分比；-1 = 首个支持屏；返回 -1 表示读不到
    virtual int Get(int monitorIndex = -1) = 0;

    // 设某个屏的百分比（0..100）；-1 = 所有支持屏
    virtual bool Set(int monitorIndex, int percent) = 0;

    // 是否有任何可调亮度的屏
    virtual bool AnySupported() = 0;

    // 把本次会话改动过的屏恢复到原始值
    virtual void RestoreAll() = 0;
};

// ---- 真实实现 A：dxva2.dll + DDC/CI（外接屏）----
// 动态加载，不产生任何链接依赖（MinGW 有 libdxva2.a 但没有头文件）
class Dxva2Brightness : public IBrightness {
public:
    Dxva2Brightness();
    ~Dxva2Brightness() override;

    std::vector<MonitorBrightness> Enumerate() override;
    int  Get(int monitorIndex = -1) override;
    bool Set(int monitorIndex, int percent) override;
    bool AnySupported() override;
    void RestoreAll() override;

private:
    struct Entry {
        HANDLE h = nullptr;
        int    monitorIndex = 0;
        int    physIndex = 0;
        int    minV = 0;
        int    maxV = 0;
        int    orig = -1;    // 本会话首次改动前的硬件值
        int    cur  = -1;    // 最近一次写入的硬件值
    };

    void Load();
    void Release();
    bool LoadOk() const { return _ok; }
    bool ReadEntry(Entry& e);
    bool WriteEntry(Entry& e, int hwValue);

    bool _ok = false;
    std::vector<Entry> _entries;

    friend BOOL CALLBACK EnumMonProc(HMONITOR, HDC, LPRECT, LPARAM);
};

// ---- 真实实现 B：WMI（笔记本内屏）----
// 内屏走 eDP，不响应 DDC/CI；dxva2 对它会"假成功"（返回成功、读回也变，但背光不动）。
// 唯一可靠通道是 ROOT\WMI 的 WmiMonitorBrightness / WmiMonitorBrightnessMethods。
// 只在有内屏的机器上可用；外接屏仍走 Dxva2Brightness。
struct IWbemServices;

class WmiBrightness : public IBrightness {
public:
    WmiBrightness();
    ~WmiBrightness() override;

    std::vector<MonitorBrightness> Enumerate() override;
    int  Get(int monitorIndex = -1) override;
    bool Set(int monitorIndex, int percent) override;
    bool AnySupported() override;
    void RestoreAll() override;

private:
    bool Init();
    void Release();
    int  ReadInternal();            // 读内屏当前亮度
    bool WriteInternal(int percent);
    bool HasInternal() const { return _hasInternal; }

    IWbemServices* _svc = nullptr;
    bool _ok = false;
    bool _hasInternal = false;      // 是否存在内屏（有 WmiMonitorBrightnessMethods 实例）
    bool _coInit = false;           // 是否由本对象初始化了 COM
    int  _orig = -1;                // 本会话首次改动前的值
    int  _cur  = -1;
};

// ---- 聚合：内屏走 WMI，外接屏走 DDC，设置与恢复都一次性下发 ----
class CompositeBrightness : public IBrightness {
public:
    CompositeBrightness();
    ~CompositeBrightness() override;

    std::vector<MonitorBrightness> Enumerate() override;
    int  Get(int monitorIndex = -1) override;
    bool Set(int monitorIndex, int percent) override;
    bool AnySupported() override;
    void RestoreAll() override;

    // 供 UI 显示：当前是否有可调屏、走的是哪条通道
    bool HasWmi() const { return _wmi != nullptr; }
    bool HasDdc() const { return _ddc != nullptr && _ddcCount > 0; }
    int  DdcCount() const { return _ddcCount; }

private:
    WmiBrightness*  _wmi = nullptr;
    Dxva2Brightness* _ddc = nullptr;
    int _ddcCount = 0;
    int _lastPct = -1;   // 最近一次成功下发的百分比（用于 Get）
};

// ---- 测试替身 ----
class FakeBrightness : public IBrightness {
public:
    explicit FakeBrightness(int initial = 100, int monitors = 1);
    std::vector<MonitorBrightness> Enumerate() override;
    int  Get(int monitorIndex = -1) override;
    bool Set(int monitorIndex, int percent) override;
    bool AnySupported() override;
    void RestoreAll() override;

    int  Writes = 0;        // 累计写入次数（含 Restore）
    bool FailNext = false;  // 下一次 Set 返回失败

private:
    std::vector<int> _vals;
    std::vector<int> _orig;
};

// ---- 恢复点（崩溃兜底）----
// 格式：<monitorIndex> <硬件值> 每行一条
class BrightnessRestoreFile {
public:
    static std::wstring Path();          // %APPDATA%\ScreenAutoOff\brightness.txt
    static bool Write(const std::vector<std::pair<int,int>>& items);
    static std::vector<std::pair<int,int>> Read();   // 空 = 不存在
    static void Clear();
};
