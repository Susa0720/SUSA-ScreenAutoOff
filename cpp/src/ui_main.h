#pragma once
#include <windows.h>
#include <vector>
#include <string>
#include "config.h"
#include "engine.h"
#include "theme.h"

namespace Gdiplus { class Graphics; }
class TimePicker;

// 主窗口状态
struct RowUI {
    Rule  rule;
    int   uid    = 0;      // 排序后用它认回原来那一行
    float y      = 0;      // 当前绘制位置
    float ty     = 0;      // 目标位置（FLIP 动画）
    float toggleP = 1.f;   // 开关动画进度
    bool  toggleTarget = true;
    float delP   = 0.f;    // 删除按钮淡入
    float delTarget = 0.f;
    bool  firstLayout = true;
    bool  overlap = false;       // 与本行同动作的规则有重叠
    float sliderP = 0.f;         // 滑块进度 0..1（拖动时跟随，松手吸附）
    bool  sliderDrag = false;    // 正在拖这一行的滑块
};

enum class Hot {
    None, Min, Close, Master, Add,
    RowToggle, RowDel, RowTimeStart, RowTimeEnd, RowIdle,
    RowAction, RowSlider, RowPct, MenuItem,
    FootMin, FootStart, FootSilent
};

class MainWindow {
public:
    static bool Register();
    static MainWindow* Create(Config* cfg, Engine* engine);

    HWND Hwnd() const { return _hwnd; }
    void TickNow() { OnTick(); }
    void RefreshStatus();
    void NotifyShow();               // 建托盘图标（仅守护进程用不上，保留给兼容）
    void CloseSettingsWindow();      // 关闭设置窗口（设置进程用）
    void ReCenter();                 // 显示前再居中一次（防止被系统摆到左上角）

private:
    static LRESULT CALLBACK WndProcStatic(HWND, UINT, WPARAM, LPARAM);
    LRESULT WndProc(UINT msg, WPARAM wp, LPARAM lp);

    void BuildRows();
    void UpdateLayout();
    void CenterOnScreen();
    void ApplyRegion();

    void Draw(HDC hdc);
    void DrawTop(Gdiplus::Graphics& g, int w);
    void DrawHead(Gdiplus::Graphics& g);
    void DrawRows(Gdiplus::Graphics& g);
    void DrawRow(Gdiplus::Graphics& g, int index, RowUI& r, int y);
    void DrawAdd(Gdiplus::Graphics& g);
    void DrawActionMenu(Gdiplus::Graphics& g);
    void DrawFoot(Gdiplus::Graphics& g);
    void DrawWindowBtn(Gdiplus::Graphics& g, int index, RECT r, bool isClose, bool hover);
    void DrawToggle(Gdiplus::Graphics& g, RECT r, float p);

    void HitTest(POINT pt, Hot& hot, int& row);
    RECT RowRect(int index) const;
    RECT ToggleRectAt(int cx, int cy) const;
    RECT MasterRect() const;
    RECT WinBtnRect(int index) const;
    RECT RowToggleRect(int i) const;
    RECT RowIdleRect(int i) const;
    RECT RowDelRect(int i) const;
    RECT RowTimeRect(int i, int which) const;
    RECT AddRect() const;
    RECT RowActionRect(int i) const;
    RECT RowSliderRect(int i) const;
    RECT RowPctRect(int i) const;
    RECT MenuRect() const;
    RECT MenuItemRect(int idx) const;
    int  ParamCx(int i) const;
    RECT FootToggleRect(int i) const;

    void OnFrame();
    void OnTick();
    Engine::Status LocalStatus() const;   // 无引擎时（设置进程）自己判定状态
    void ScheduleSave();
    void SaveNow();
    void AddRow();
    void DeleteRow(int i);
    void Reorder();
    void RecalcOverlap();
    void ClampScroll();
    void OpenPicker(int row, int which);
    void ClosePicker();
    void BeginEditIdle(int row);
    void CommitEditIdle();
    void CancelEditIdle();
    void SetAction(int row, int action);
    void BeginEditPct(int row);
    void CommitEditPct();
    void CancelEditPct();
    void SliderFromX(int row, int x);
    int  DefaultBrightness();

    static void CALLBACK FrameTimer(HWND, UINT, UINT_PTR, DWORD);
    static void CALLBACK TickTimer(HWND, UINT, UINT_PTR, DWORD);

    HWND    _hwnd = nullptr;
    Config* _cfg = nullptr;
    Engine* _engine = nullptr;

    std::vector<RowUI> _rows;
    float _toggleMaster = 0.f;  bool _toggleMasterTarget = false;
    float _toggleMin = 1.f;     bool _toggleMinTarget = true;
    float _toggleStart = 0.f;   bool _toggleStartTarget = false;
    float _toggleSilent = 1.f;  bool _toggleSilentTarget = true;

    // 布局缓存
    int _w = 0, _h = 0, _topH = 0, _headY = 0, _listY = 0, _listH = 0, _addY = 0, _footY = 0;
    int _colEn = 0, _colTime = 0, _colIdle = 0, _colAct = 0, _colAction = 0, _colParam = 0;
    int _padL = 0, _padR = 0;

    float _scroll = 0.f, _scrollT = 0.f;

    Hot   _hot = Hot::None;
    int   _hotRow = -1;
    POINT _dragStart{};
    bool  _dragging = false;

    // 阈值键入框
    int          _editRow = -1;
    std::wstring _editText;
    bool         _editFresh = false;

    // 动作下拉菜单
    int _menuRow = -1;

    // 百分比键入框
    int          _briRow = -1;
    std::wstring _briText;
    bool         _briFresh = false;

    // 时间选择器
    TimePicker* _picker = nullptr;
    int _pickRow = -1, _pickCol = -1;
    int _nextUid = 1;
    bool _autoStartDirty = false;   // 启动时发现注册表与配置不一致，需要落盘一次

    // 保存防抖
    bool  _savePending = false;
    DWORD _saveDue = 0;

    bool _inTray = false;
    bool _reallyExit = false;
    Engine::Status _lastStatus = Engine::MasterOff;
    HICON _iconBig = nullptr;
    HICON _iconSmall = nullptr;

    // 双缓冲
    HDC     _memDC = nullptr;
    HBITMAP _memBmp = nullptr;
    int     _memW = 0, _memH = 0;

public:
    // 供 TimePicker 回调
    void OnPickerValue(int row, int field, int col, int value);
    RECT PickerAnchor(int row, int which) const;
    void SyncConfigFromRows();
};
