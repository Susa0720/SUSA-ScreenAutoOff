#pragma once
#include <string>
#include <vector>

// ---- 一条规则 ----
// action: 0 = 关闭屏幕（v1.0 只有这一种，旧配置缺字段一律按 0）
//         1 = 调整亮度
struct Rule {
    bool  enabled     = true;
    int   startMinute = -1;   // -1 = 未填
    int   endMinute   = -1;
    int   action      = 0;
    int   idleMinutes = 5;    // action = 0 时使用
    int   brightness  = -1;   // action = 1 时使用，0..100，-1 = 未设
};

// ---- 全局配置 ----
struct Config {
    bool masterOn          = true;
    bool minimizeToTaskbar = true;
    bool runAtStartup      = true;
    bool silentStart       = true;
    std::vector<Rule> rules;
    // 仅内存用，不序列化：本次是首次运行（配置文件不存在）
    bool firstRun          = false;
};

// ---- 配置读写 ----
class ConfigStore {
public:
    static std::wstring DirPath();     // %APPDATA%\ScreenAutoOff
    static std::wstring FilePath();    // ...\config.json
    static std::wstring BadFilePath(); // ...\config.bad.json
    static std::wstring RestorePath(); // ...\restore.txt

    // 读；失败返回默认配置，并把坏文件另存为 config.bad.json
    static Config Load();
    // 原子写
    static bool Save(const Config& cfg);

    // 恢复点
    static bool WriteRestorePoint(int seconds);
    static int  ReadRestorePoint();    // -1 表示不存在
    static void ClearRestorePoint();
};

int  ClampIdle(int v);      // 1..180
int  ClampMinute(int v);    // 0..1439
int  ClampBrightness(int v);// 1..100（最暗是 1%，0 会让部分屏全黑）
