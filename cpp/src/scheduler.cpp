#include "scheduler.h"

namespace Scheduler {

bool IsComplete(const Rule& r) {
    return r.startMinute >= 0 && r.endMinute >= 0;
}

bool InWindow(int startMinute, int endMinute, int nowMinute) {
    if (startMinute == endMinute) return true;                 // 全天
    if (startMinute < endMinute)
        return nowMinute >= startMinute && nowMinute <= endMinute;  // 闭区间
    return nowMinute >= startMinute || nowMinute <= endMinute;      // 跨零点
}

int ActiveThreshold(const Config& cfg, int nowMinute) {
    if (!cfg.masterOn) return -1;                              // 总开关关
    int best = -1;
    for (size_t i = 0; i < cfg.rules.size(); ++i) {
        const Rule& r = cfg.rules[i];
        if (!r.enabled) continue;
        if (r.action != 0) continue;                           // 只要关屏规则
        if (!IsComplete(r)) continue;
        if (!InWindow(r.startMinute, r.endMinute, nowMinute)) continue;
        int m = ClampIdle(r.idleMinutes);
        if (best < 0 || m < best) best = m;                    // 多条命中取最小
    }
    return best;
}

EvalResult Evaluate(const Config& cfg, int nowMinute) {
    EvalResult out;
    if (!cfg.masterOn) return out;                             // 总开关关：什么都不做

    for (size_t i = 0; i < cfg.rules.size(); ++i) {
        const Rule& r = cfg.rules[i];
        if (!r.enabled) continue;
        if (!IsComplete(r)) continue;
        if (!InWindow(r.startMinute, r.endMinute, nowMinute)) continue;

        if (r.action == 0) {
            int m = ClampIdle(r.idleMinutes);
            if (out.blankMinutes < 0 || m < out.blankMinutes) out.blankMinutes = m;
        } else {
            if (r.brightness < 0) continue;                    // 亮度没设过，跳过
            int b = ClampBrightness(r.brightness);
            if (out.brightness < 0 || b < out.brightness) out.brightness = b;  // 取最暗
        }
    }
    return out;
}

bool Overlaps(const Rule& a, const Rule& b) {
    if (!IsComplete(a) || !IsComplete(b)) return false;
    // 任一条是全天（起止相同）就一定相交
    if (a.startMinute == a.endMinute || b.startMinute == b.endMinute) return true;
    // 闭区间：四条端点里任意一条落在对方区间内，就算相交
    return InWindow(b.startMinute, b.endMinute, a.startMinute)
        || InWindow(b.startMinute, b.endMinute, a.endMinute)
        || InWindow(a.startMinute, a.endMinute, b.startMinute)
        || InWindow(a.startMinute, a.endMinute, b.endMinute);
}

}
