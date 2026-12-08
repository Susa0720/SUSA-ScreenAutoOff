#pragma once
#include "config.h"
#include "power.h"
#include "brightness.h"

// 引擎：每秒判定一次。
//   关屏规则 → 接管系统"关闭显示器"超时（不自己关屏，交给 Windows）
//   亮度规则 → 直接写显示器背光（进/出时段立刻切换）
class Engine {
public:
    Engine(const Config& cfg, IPower* power, IBrightness* bright = nullptr);
    ~Engine();

    void Start();
    void Stop();

    // 每秒调用一次（由主窗口定时器驱动）
    void Tick();

    // 立即还原系统原值与亮度并清除恢复点
    void Restore();

    // 启动时调用：上次非正常退出留下的恢复点，先还原再干活
    void RecoverFromCrash();

    bool IsActive() const { return _applied >= 0; }
    int  AppliedSeconds() const { return _applied; }

    // 三态文案
    enum Status { MasterOff, OutOfWindow, Active };
    Status CurrentStatus() const;

    void SetConfig(const Config& cfg) { _cfg = cfg; }

    // 供 UI 同步显示：当前由引擎下发的亮度（-1 = 未接管）
    int AppliedBrightness() const { return _appliedBrightness; }

private:
    void Apply(int wantSeconds);
    void ApplyBrightness(int wantPercent);
    void RestoreBlank();       // 只还系统超时
    void RestoreBrightness();  // 只还亮度

    Config  _cfg;
    IPower* _power;
    IBrightness* _bright;
    bool _ownBright = false;          // 是否由本对象创建，决定析构时是否 delete

    int  _original  = -1;   // 接管前的系统值（秒）
    int  _applied   = -1;   // 当前写进去的值（秒），-1 = 未接管
    int  _appliedBrightness = -1;  // 当前下发的亮度百分比，-1 = 未接管
    bool _hasSaved  = false;// restore.txt 是否已写
    bool _started   = false;
};
