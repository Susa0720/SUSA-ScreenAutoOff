#include "engine.h"
#include "scheduler.h"
#include <windows.h>

static int NowMinute() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return st.wHour * 60 + st.wMinute;
}

Engine::Engine(const Config& cfg, IPower* power) : _cfg(cfg), _power(power) {}

Engine::~Engine() { Restore(); }

void Engine::Start() {
    if (_started) return;
    _started = true;
    RecoverFromCrash();
}

void Engine::Stop() {
    Restore();
    _started = false;
}

void Engine::RecoverFromCrash() {
    int saved = ConfigStore::ReadRestorePoint();
    if (saved < 0) return;
    // 上次没正常退出：把系统值还原回去，再删掉恢复点
    _power->SetMonitorTimeoutSeconds(saved);
    ConfigStore::ClearRestorePoint();
    _original = saved;
    _applied = -1;
    _hasSaved = false;
}

void Engine::Apply(int wantSeconds) {
    if (wantSeconds < 0) wantSeconds = 0;

    if (!_hasSaved) {
        // 先落盘再改系统：顺序反了，改到一半崩溃就找不回原值
        int orig = _power->GetMonitorTimeoutSeconds();
        if (orig < 0) return;              // 读不到就不接管，下一跳再试
        _original = orig;
        ConfigStore::WriteRestorePoint(orig);
        _hasSaved = true;
    }

    if (_power->SetMonitorTimeoutSeconds(wantSeconds))
        _applied = wantSeconds;
    // 写失败：保持 _applied 不变，下一跳重试
}

void Engine::Restore() {
    if (_applied < 0 && !_hasSaved) return;   // 幂等

    int back = (_original >= 0) ? _original : 0;
    _power->SetMonitorTimeoutSeconds(back);
    ConfigStore::ClearRestorePoint();

    _applied = -1;
    _hasSaved = false;
    _original = -1;
}

void Engine::Tick() {
    if (!_started) return;

    int threshold = Scheduler::ActiveThreshold(_cfg, NowMinute());
    if (threshold > 0) {
        Apply(threshold * 60);
    } else {
        Restore();
    }
}

Engine::Status Engine::CurrentStatus() const {
    if (!_cfg.masterOn) return MasterOff;
    if (_applied >= 0) return Active;
    return OutOfWindow;
}
