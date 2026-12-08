#include "config.h"
#include <windows.h>
#include <shlobj.h>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>

#pragma comment(lib, "shell32.lib")

int ClampIdle(int v)   { if (v < 1) return 1; if (v > 180) return 180; return v; }
int ClampMinute(int v) { if (v < 0) return 0; if (v > 1439) return 1439; return v; }
int ClampBrightness(int v) { if (v < 1) return 1; if (v > 100) return 100; return v; }

static std::wstring EnvDir() {
    wchar_t buf[MAX_PATH] = {0};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L".";
    return std::wstring(buf) + L"\\ScreenAutoOff";
}

std::wstring ConfigStore::DirPath()   { return EnvDir(); }
std::wstring ConfigStore::FilePath()  { return EnvDir() + L"\\config.json"; }
std::wstring ConfigStore::BadFilePath(){ return EnvDir() + L"\\config.bad.json"; }
std::wstring ConfigStore::RestorePath(){ return EnvDir() + L"\\restore.txt"; }

static bool EnsureDir() {
    std::wstring d = ConfigStore::DirPath();
    DWORD a = GetFileAttributesW(d.c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return true;
    return CreateDirectoryW(d.c_str(), nullptr) != 0;
}

static std::string ReadAllBytes(const std::wstring& path, bool& ok) {
    ok = false;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return std::string();
    LARGE_INTEGER sz{};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (1 << 20)) { CloseHandle(h); return std::string(); }
    std::string out; out.resize((size_t)sz.QuadPart);
    DWORD got = 0;
    BOOL r = ReadFile(h, &out[0], (DWORD)out.size(), &got, nullptr);
    CloseHandle(h);
    if (!r) return std::string();
    out.resize(got);
    ok = true;
    return out;
}

static bool WriteAllBytes(const std::wstring& path, const std::string& data) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD wrote = 0;
    BOOL r = WriteFile(h, data.data(), (DWORD)data.size(), &wrote, nullptr);
    CloseHandle(h);
    return r && wrote == data.size();
}

// ---------- 极简 JSON 扫描 ----------
// 只解析本程序自己写出的固定结构，不做通用解析。

static const char* SkipWs(const char* p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p;
    return p;
}

// 找到 "key" 后面冒号之后的位置；找不到返回 nullptr
static const char* FindKey(const char* p, const char* end, const char* key) {
    size_t klen = strlen(key);
    while (p && p < end) {
        const char* q = (const char*)memchr(p, '"', (size_t)(end - p));
        if (!q) return nullptr;
        ++q;
        if ((size_t)(end - q) > klen && strncmp(q, key, klen) == 0 && q[klen] == '"') {
            const char* c = SkipWs(q + klen + 1);
            if (c < end && *c == ':') return SkipWs(c + 1);
        }
        p = q;
    }
    return nullptr;
}

static bool ReadBool(const char* p, const char* end, bool def) {
    if (!p) return def;
    if (p + 4 <= end && strncmp(p, "true", 4) == 0) return true;
    if (p + 5 <= end && strncmp(p, "false", 5) == 0) return false;
    return def;
}

static int ReadIntOrMinus1(const char* p, const char* end, int def) {
    if (!p) return def;
    if (p + 4 <= end && strncmp(p, "null", 4) == 0) return def;
    char buf[32] = {0};
    int i = 0;
    if (p < end && *p == '-') buf[i++] = *p++;
    while (p < end && *p >= '0' && *p <= '9' && i < 30) buf[i++] = *p++;
    if (i == 0) return def;
    return atoi(buf);
}

static void ParseRules(const char* arr, const char* end, std::vector<Rule>& out) {
    const char* p = arr;
    while (p && p < end) {
        const char* ob = (const char*)memchr(p, '{', (size_t)(end - p));
        if (!ob) break;
        const char* cb = (const char*)memchr(ob, '}', (size_t)(end - ob));
        if (!cb) break;
        Rule r;
        r.enabled     = ReadBool(FindKey(ob, cb, "enabled"), cb, true);
        r.startMinute = ReadIntOrMinus1(FindKey(ob, cb, "startMinute"), cb, -1);
        r.endMinute   = ReadIntOrMinus1(FindKey(ob, cb, "endMinute"), cb, -1);
        r.idleMinutes = ClampIdle(ReadIntOrMinus1(FindKey(ob, cb, "idleMinutes"), cb, 5));
        r.action      = ReadIntOrMinus1(FindKey(ob, cb, "action"), cb, 0);
        if (r.action != 1) r.action = 0;
        r.brightness  = ReadIntOrMinus1(FindKey(ob, cb, "brightness"), cb, -1);
        if (r.brightness >= 0) r.brightness = ClampBrightness(r.brightness);
        if (r.startMinute >= 0) r.startMinute = ClampMinute(r.startMinute);
        if (r.endMinute   >= 0) r.endMinute   = ClampMinute(r.endMinute);
        out.push_back(r);
        p = cb + 1;
    }
}

// 首次安装的预设：一条规则 23:00–07:00、阈值 5 分钟，但不启用
static void ApplyPreset(Config& cfg) {
    cfg.masterOn          = true;
    cfg.minimizeToTaskbar = true;
    cfg.runAtStartup      = true;
    cfg.silentStart       = true;
    cfg.rules.clear();
    Rule r;
    r.enabled     = false;
    r.startMinute = 23 * 60;   // 1380
    r.endMinute   = 7 * 60;    // 420
    r.idleMinutes = 5;
    cfg.rules.push_back(r);
}

Config ConfigStore::Load() {
    Config cfg;   // 默认值
    bool ok = false;
    std::string raw = ReadAllBytes(FilePath(), ok);
    if (!ok) {
        // 配置文件不存在或读不出来 —— 首次安装，套用预设
        ApplyPreset(cfg);
        cfg.firstRun = true;
        return cfg;
    }

    const char* p = raw.c_str();
    const char* end = p + raw.size();

    cfg.masterOn          = ReadBool(FindKey(p, end, "masterOn"), end, false);
    cfg.minimizeToTaskbar = ReadBool(FindKey(p, end, "minimizeToTaskbar"), end, true);
    cfg.runAtStartup      = ReadBool(FindKey(p, end, "runAtStartup"), end, false);
    cfg.silentStart       = ReadBool(FindKey(p, end, "silentStart"), end, true);

    const char* rulesKey = FindKey(p, end, "rules");
    if (rulesKey && *rulesKey == '[') {
        const char* close = (const char*)memchr(rulesKey, ']', (size_t)(end - rulesKey));
        const char* arrEnd = close ? close : end;
        cfg.rules.clear();
        ParseRules(rulesKey + 1, arrEnd, cfg.rules);
    }
    return cfg;
}

bool ConfigStore::Save(const Config& cfg) {
    if (!EnsureDir()) return false;

    std::string s;
    s.reserve(1024);
    s += "{\n";
    s += "  \"masterOn\": ";          s += cfg.masterOn ? "true" : "false"; s += ",\n";
    s += "  \"minimizeToTaskbar\": "; s += cfg.minimizeToTaskbar ? "true" : "false"; s += ",\n";
    s += "  \"runAtStartup\": ";      s += cfg.runAtStartup ? "true" : "false"; s += ",\n";
    s += "  \"silentStart\": ";       s += cfg.silentStart ? "true" : "false"; s += ",\n";
    s += "  \"rules\": [\n";
    char buf[256];
    for (size_t i = 0; i < cfg.rules.size(); ++i) {
        const Rule& r = cfg.rules[i];
        std::string st = (r.startMinute >= 0) ? std::to_string(ClampMinute(r.startMinute)) : "null";
        std::string en = (r.endMinute   >= 0) ? std::to_string(ClampMinute(r.endMinute))   : "null";
        std::string br = (r.brightness  >= 0) ? std::to_string(ClampBrightness(r.brightness)) : "null";
        snprintf(buf, sizeof(buf),
                 "    { \"enabled\": %s, \"startMinute\": %s, \"endMinute\": %s, "
                 "\"action\": %d, \"idleMinutes\": %d, \"brightness\": %s }%s\n",
                 r.enabled ? "true" : "false", st.c_str(), en.c_str(),
                 r.action == 1 ? 1 : 0, ClampIdle(r.idleMinutes), br.c_str(),
                 (i + 1 < cfg.rules.size()) ? "," : "");
        s += buf;
    }
    s += "  ]\n}\n";

    // 原子写
    std::wstring tmp = FilePath() + L".tmp";
    if (!WriteAllBytes(tmp, s)) return false;
    if (!MoveFileExW(tmp.c_str(), FilePath().c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool ConfigStore::WriteRestorePoint(int seconds) {
    if (!EnsureDir()) return false;
    std::string s = std::to_string(seconds);
    std::wstring tmp = RestorePath() + L".tmp";
    if (!WriteAllBytes(tmp, s)) return false;
    if (!MoveFileExW(tmp.c_str(), RestorePath().c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

int ConfigStore::ReadRestorePoint() {
    bool ok = false;
    std::string raw = ReadAllBytes(RestorePath(), ok);
    if (!ok || raw.empty()) return -1;
    return atoi(raw.c_str());
}

void ConfigStore::ClearRestorePoint() {
    DeleteFileW(RestorePath().c_str());
}
