#pragma once
#include "config.h"

// 时段判定与阈值选择。全部纯函数，无状态，便于单元测试。
namespace Scheduler {

// 当前时刻是否落在 [start, end) 内（支持跨零点；start==end 视为全天）
bool InWindow(int startMinute, int endMinute, int nowMinute);

// 当前生效的阈值（分钟）。返回 -1 表示此刻不应接管。
int ActiveThreshold(const Config& cfg, int nowMinute);

// 两条规则的时段是否有交集（任一线未填完整返回 false）
bool Overlaps(const Rule& a, const Rule& b);

// 规则是否已填完整
bool IsComplete(const Rule& r);

}
