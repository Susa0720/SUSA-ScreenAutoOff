#pragma once
#include <string>
#include <vector>

// ---- 一条规则 ----
struct Rule {
    bool  enabled = true;
    int   startMinute = -1;   // -1 = 未填
    int   endMinute   = -1;
    int   idleMinutes = 5;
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
