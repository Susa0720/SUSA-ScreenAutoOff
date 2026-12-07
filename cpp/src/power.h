#pragma once

// 显示器超时控制抽象。真实现走 powrprof，测试用假实现。
class IPower {
public:
    virtual ~IPower() {}
    // 返回当前交流电源的「关闭显示器」超时秒数；0 = 从不关闭；-1 = 读取失败
    virtual int  GetMonitorTimeoutSeconds() = 0;
    virtual bool SetMonitorTimeoutSeconds(int seconds) = 0;
};

// 真实实现
class SystemPower : public IPower {
public:
    int  GetMonitorTimeoutSeconds() override;
    bool SetMonitorTimeoutSeconds(int seconds) override;
};

// 假实现（单元测试用）
class FakePower : public IPower {
public:
    int  Current = 0;
    int  Writes = 0;
    bool FailNext = false;

    int  GetMonitorTimeoutSeconds() override { return Current; }
    bool SetMonitorTimeoutSeconds(int seconds) override {
        if (FailNext) { FailNext = false; return false; }
        Current = seconds;
        ++Writes;
        return true;
    }
};
