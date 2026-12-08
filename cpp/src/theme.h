#pragma once
#include <windows.h>
#include <math.h>

// 颜色、字号、尺寸的唯一来源。数值与 C# 版 Theme.cs 一一对应。
namespace Theme {

// ---- 颜色 ----
const COLORREF Canvas       = RGB(0xF5, 0xF5, 0xF5);
const COLORREF Card         = RGB(0xFF, 0xFF, 0xFF);
const COLORREF Ink          = RGB(0x11, 0x11, 0x11);
const COLORREF Muted        = RGB(0x8A, 0x8A, 0x8A);
const COLORREF Line         = RGB(0xE5, 0xE5, 0xE5);
const COLORREF Placeholder  = RGB(0xC4, 0xC4, 0xC4);
const COLORREF Off          = RGB(0xD4, 0xD4, 0xD4);
const COLORREF Danger       = RGB(0xD9, 0x30, 0x25);
const COLORREF BtnBg        = RGB(0xF7, 0xF7, 0xF7);
const COLORREF BtnLine      = RGB(0xEC, 0xEC, 0xEC);
const COLORREF BtnHover     = RGB(0xE6, 0xE6, 0xE6);
const COLORREF BtnHoverLine = RGB(0xDE, 0xDE, 0xDE);
const COLORREF BtnDown      = RGB(0xDC, 0xDC, 0xDC);
const COLORREF EnGray       = RGB(0xB4, 0xB4, 0xB4);
const COLORREF EditLine     = RGB(0xD0, 0xD0, 0xD0);
const COLORREF Warn         = RGB(0xC9, 0x97, 0x00);   // 亮度类重叠提示（黄）

// ---- 布局（逻辑像素）----
constexpr int   WinW        = 600;
constexpr float TopPadT     = 14.f;
constexpr float TopPadL     = 20.f;
constexpr float TopPadR     = 22.f;
constexpr float TopPadB     = 12.f;
constexpr float LineGap     = 6.f;
constexpr float RowH        = 52.f;
constexpr float HeadH       = 26.f;
constexpr float AddH        = 46.f;
constexpr float FootRowH    = 30.f;
constexpr float FootPadT    = 10.f;
constexpr float FootPadB    = 12.f;
constexpr float ColEn       = 48.f;
constexpr float ColTime     = 216.f;   // 生效时段列（含重叠提示留白）
constexpr float ColAction   = 94.f;    // 执行动作列
constexpr float ActionBoxW  = 86.f;
constexpr float ActionBoxH  = 28.f;
constexpr float SliderW     = 96.f;
constexpr float PctW        = 44.f;
constexpr float ColIdle     = 116.f;   // 参数设置列（运行时按剩余宽度算）
constexpr float ColAct      = 26.f;
constexpr float TimeW       = 58.f;
constexpr float DashW       = 24.f;
constexpr float WinBtnD     = 32.f;
constexpr float WinBtnGap   = 24.f;
constexpr float ToggleW     = 34.f;
constexpr float ToggleH     = 20.f;
constexpr int   MaxRows     = 3;
constexpr int   Radius      = 10;

// 字体族
#define FONT_CN L"Microsoft YaHei UI"
#define FONT_EN L"Segoe UI"

// 动画时长（秒）
constexpr float DurToggle   = 0.220f;
constexpr float DurFlip     = 0.280f;
constexpr float DurScroll   = 0.180f;
constexpr float DurFade     = 0.160f;

// DPI 缩放
extern float g_scale;

inline int S(float v) { return (int)(v * g_scale + 0.5f); }

// 指数逼近：每秒收敛到目标的比例 = 1 - pow(0.001, dt/duration)
inline float Approach(float cur, float target, float dt, float duration) {
    if (duration <= 0.f) return target;
    float k = 1.f - powf(0.001f, dt / duration);
    if (k < 0.f) k = 0.f;
    if (k > 1.f) k = 1.f;
    return cur + (target - cur) * k;
}

inline float Ease(float t) {
    if (t < 0.f) t = 0.f;
    if (t > 1.f) t = 1.f;
    float u = 1.f - t;
    return 1.f - u * u * u;
}

}  // namespace Theme
