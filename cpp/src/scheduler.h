#pragma once
#include "config.h"

// 时段判定与阈值选择。全部纯函数，无状态，便于单元测试。
namespace Scheduler {

// 当前时刻是否落在 [start, end] 内（闭区间；支持跨零点；start==end 视为全天）
bool InWindow(int startMinute, int endMinute, int nowMinute);

// 当前生效的关屏阈值（分钟）。返回 -1 表示此刻不应接管。
// 仅统计 action==0 且已启用的规则，多条命中取最小值。
int ActiveThreshold(const Config& cfg, int nowMinute);

// 一次判定的完整结果：两类动作各自独立，互不影响
struct EvalResult {
    int blankMinutes = -1;   // 关屏阈值（分钟），-1 = 不该接管
    int brightness   = -1;   // 亮度百分比 1..100，-1 = 不该接管
    bool any() const { return blankMinutes >= 0 || brightness >= 0; }
};

// 当前时刻应执行什么。关屏与亮度分别取各自命中规则里的最小值。
// 一条都不命中时两者都是 -1（调用方据此恢复）。
EvalResult Evaluate(const Config& cfg, int nowMinute);

// 两条规则的时段是否有交集（任一线未填完整返回 false）
bool Overlaps(const Rule& a, const Rule& b);

// 规则是否已填完整
bool IsComplete(const Rule& r);

}
