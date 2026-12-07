#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <functional>
#include <string>

// 时间选择浮层：两列滚轮（时 0-23 / 分 0-59）
// 交互：点击选中、滚轮滚动、上下拖动（跟手 + 松手吸附）、数字直输、↑↓ 微调、Enter/Esc 关闭
class TimePicker {
public:
    TimePicker();
    ~TimePicker();

    void Register(HINSTANCE hinst);
    // anchor 为屏幕坐标的锚点矩形，浮层在下方弹出，空间不足则翻到上方
    void ShowAt(HWND owner, int anchorLeft, int anchorTop, int anchorRight, int anchorBottom,
                int hour, int minute, int column);
    void Hide();
    bool IsVisible() const { return _hwnd && IsWindowVisible(_hwnd); }

    // 用户改值（column: 0=时 1=分）
    std::function<void(int column, int value)> Picked;

private:
    static LRESULT CALLBACK WndProcStatic(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT, WPARAM, LPARAM);
    void Draw(HDC);
    void DrawColumn(Gdiplus::Graphics& g, int col, float x);
    void StartAnim();
    void CenterOn(int col, int value);
    void CommitTyped();
    void RaisePick(int col);
    void Layout();

    HWND _hwnd = nullptr;
    HWND _owner = nullptr;

    int _hour = 0, _minute = 0;
    int _activeCol = 0;

    // 动画位置（浮点，单位为“项”）
    float _off[2] = { 0.f, 0.f };
    float _tgt[2] = { 0.f, 0.f };
    float _vel[2] = { 0.f, 0.f };

    // 拖动
    int _dragCol = -1;
    float _dragStartY = 0.f;
    float _dragStartOff = 0.f;
    int _dragStartRow = -1;
    bool _moved = false;

    // 键盘输入
    std::wstring _typed;
    bool _typedFresh = false;

    ULONGLONG _lastFrame = 0;
    int _width = 130, _height = 180;
    float _scale = 1.f;
};
