#include "engine.h"
#include "scheduler.h"
#include <windows.h>

static int NowMinute() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return st.wHour * 60 + st.wMinute;
}

Engine::Engine(const Config& cfg, IPower* power, IBrightness* bright)
    : _cfg(cfg), _power(power), _bright(bright) {
    if (!_bright) {
        _bright = new CompositeBrightness();
        _ownBright = true;
    }
}

Engine::~Engine() {
    Restore();
    if (_ownBright && _bright) { delete _bright; _bright = nullptr; }
}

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
    // 系统超时
    int saved = ConfigStore::ReadRestorePoint();
    if (saved >= 0) {
        _power->SetMonitorTimeoutSeconds(saved);
        ConfigStore::ClearRestorePoint();
        _original = saved;
        _applied = -1;
        _hasSaved = false;
    }

    // 亮度：把上次没来得及恢复的屏调回去
    auto items = BrightnessRestoreFile::Read();
    if (!items.empty()) {
        if (_bright) {
            for (auto& it : items) _bright->Set(it.first, it.second);
        }
        BrightnessRestoreFile::Clear();
        _appliedBrightness = -1;
    }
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

void Engine::ApplyBrightness(int wantPercent) {
    if (!_bright) return;
    if (wantPercent < 1) wantPercent = 1;      // 最小 1%，0 会让部分屏全黑无法辨识
    if (wantPercent > 100) wantPercent = 100;
    if (_appliedBrightness == wantPercent) return;   // 没变化就不动硬件

    if (_appliedBrightness < 0) {
        // 首次接管：先落盘当前亮度，崩溃后能恢复
        int orig = _bright->Get(-1);
        if (orig >= 0) {
            std::vector<std::pair<int,int>> one;
            one.push_back(std::make_pair(-1, orig));
            BrightnessRestoreFile::Write(one);
        }
    }

    if (_bright->Set(-1, wantPercent))     // -1 = 所有可控屏一次性下发
        _appliedBrightness = wantPercent;
}

void Engine::RestoreBrightness() {
    if (_appliedBrightness < 0) return;    // 没接管过，别乱动用户亮度
    if (_bright) _bright->RestoreAll();
    BrightnessRestoreFile::Clear();
    _appliedBrightness = -1;
}

void Engine::RestoreBlank() {
    if (_applied < 0 && !_hasSaved) return;   // 幂等
    int back = (_original >= 0) ? _original : 0;
    _power->SetMonitorTimeoutSeconds(back);
    ConfigStore::ClearRestorePoint();
    _applied = -1;
    _hasSaved = false;
    _original = -1;
}

void Engine::Restore() {
    RestoreBlank();
    RestoreBrightness();
}

void Engine::Tick() {
    if (!_started) return;

    Scheduler::EvalResult r = Scheduler::Evaluate(_cfg, NowMinute());

    // 关屏：只改系统超时（别碰亮度，两条线各自独立）
    if (r.blankMinutes > 0) Apply(r.blankMinutes * 60);
    else RestoreBlank();

    // 亮度：直接写背光，不等空闲
    if (r.brightness > 0) ApplyBrightness(r.brightness);
    else RestoreBrightness();
}

Engine::Status Engine::CurrentStatus() const {
    if (!_cfg.masterOn) return MasterOff;
    if (_applied >= 0 || _appliedBrightness >= 0) return Active;
    return OutOfWindow;
}
