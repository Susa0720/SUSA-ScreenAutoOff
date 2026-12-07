#pragma once
#include "config.h"
#include "power.h"

// 引擎：每秒判定一次，决定是否接管系统"关闭显示器"超时。
// 不检测空闲、不自己关屏、不点亮——全部交给 Windows。
class Engine {
public:
    Engine(const Config& cfg, IPower* power);
    ~Engine();

    void Start();
    void Stop();

    // 每秒调用一次（由主窗口定时器驱动）
    void Tick();

    // 立即还原系统原值并清除恢复点
    void Restore();

    // 启动时调用：上次非正常退出留下的恢复点，先还原再干活
    void RecoverFromCrash();

    bool IsActive() const { return _applied >= 0; }
    int  AppliedSeconds() const { return _applied; }

    // 三态文案
    enum Status { MasterOff, OutOfWindow, Active };
    Status CurrentStatus() const;

    void SetConfig(const Config& cfg) { _cfg = cfg; }

private:
    void Apply(int wantSeconds);

    Config  _cfg;
    IPower* _power;

    int  _original  = -1;   // 接管前的系统值（秒）
    int  _applied   = -1;   // 当前写进去的值（秒），-1 = 未接管
    bool _hasSaved  = false;// restore.txt 是否已写
    bool _started   = false;
};
