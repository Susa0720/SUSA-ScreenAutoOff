#include "ui_main.h"
#include "ui_picker.h"
#include "scheduler.h"
#include "autostart.h"
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <cstdio>
#include <algorithm>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

using namespace Gdiplus;

namespace Theme { float g_scale = 1.f; }

static const wchar_t* kClass = L"ScreenAutoOffMain";
static const UINT_PTR TIMER_FRAME = 1;
static const UINT_PTR TIMER_TICK  = 2;

static MainWindow* g_main = nullptr;

// ---------- 工具 ----------
// 主显示器工作区的居中坐标。
// 不用"鼠标所在屏"：开机自启时鼠标位置是随机的，窗口会被甩到副屏上去。
static void PrimaryCentered(int w, int h, int& x, int& y) {
    POINT zero = { 0, 0 };
    HMONITOR mon = MonitorFromPoint(zero, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = { sizeof(MONITORINFO) };
    if (!GetMonitorInfoW(mon, &mi)) {
        x = (GetSystemMetrics(SM_CXSCREEN) - w) / 2;
        y = (GetSystemMetrics(SM_CYSCREEN) - h) / 2;
        return;
    }
    x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
    y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 2;
}

static void RoundPath(GraphicsPath& p, const RectF& rc, float radius) {
    float d = radius * 2.f;
    if (d > rc.Width)  d = rc.Width;
    if (d > rc.Height) d = rc.Height;
    if (d <= 0) { p.AddRectangle(rc); return; }
    p.AddArc(rc.X, rc.Y, d, d, 180, 90);
    p.AddArc(rc.X + rc.Width - d, rc.Y, d, d, 270, 90);
    p.AddArc(rc.X + rc.Width - d, rc.Y + rc.Height - d, d, d, 0, 90);
    p.AddArc(rc.X, rc.Y + rc.Height - d, d, d, 90, 90);
    p.CloseFigure();
}

static void FillRoundF(Graphics& g, const RectF& rc, float radius, Color color) {
    GraphicsPath p;
    RoundPath(p, rc, radius);
    SolidBrush b(color);
    g.FillPath(&b, &p);
}

static void StrokeRoundF(Graphics& g, const RectF& rc, float radius, Color color, float width) {
    RectF r2(rc.X + width / 2.f, rc.Y + width / 2.f,
             rc.Width - width, rc.Height - width);
    if (r2.Width <= 0.f || r2.Height <= 0.f) return;
    GraphicsPath p;
    RoundPath(p, r2, radius);
    Pen pen(color, width);
    g.DrawPath(&pen, &p);
}

static void FillRound(Graphics& g, const RECT& rc, int radius, Color color) {    GraphicsPath p;
    float d = (float)radius * 2.f;
    float x = (float)rc.left, y = (float)rc.top;
    float w = (float)(rc.right - rc.left), h = (float)(rc.bottom - rc.top);
    if (d > w) d = w;
    if (d > h) d = h;
    if (d <= 0) { SolidBrush b(color); g.FillRectangle(&b, x, y, w, h); return; }
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
    SolidBrush b(color);
    g.FillPath(&b, &p);
}

static void StrokeRound(Graphics& g, const RECT& rc, int radius, Color color, float width) {
    GraphicsPath p;
    float d = (float)radius * 2.f;
    float x = (float)rc.left + width / 2.f, y = (float)rc.top + width / 2.f;
    float w = (float)(rc.right - rc.left) - width, h = (float)(rc.bottom - rc.top) - width;
    if (d > w) d = w;
    if (d > h) d = h;
    if (d <= 0) return;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
    Pen pen(color, width);
    g.DrawPath(&pen, &p);
}

static void Text(Graphics& g, const wchar_t* s, Font* f, Color c,
                 float x, float y, float w, float h, StringAlignment ha = StringAlignmentNear) {
    SolidBrush b(c);
    StringFormat fmt;
    fmt.SetAlignment(ha);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    g.DrawString(s, -1, f, RectF(x, y, w, h), &fmt, &b);
}

static void HLine(Graphics& g, int x1, int x2, int y, Color c) {
    Pen pen(c, 1.f);
    g.DrawLine(&pen, (float)x1, (float)y + 0.5f, (float)x2, (float)y + 0.5f);
}

// ---------- 窗口 ----------
bool MainWindow::Register() {
    HINSTANCE hi = GetModuleHandleW(nullptr);
    HICON icoBig = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(101), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED);
    HICON icoSmall = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                       GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProcStatic;
    wc.hInstance = hi;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = icoBig ? icoBig : LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = icoSmall ? icoSmall : wc.hIcon;
    wc.lpszClassName = kClass;
    return RegisterClassExW(&wc) != 0;
}

MainWindow* MainWindow::Create(Config* cfg, Engine* engine) {
    MainWindow* mw = new MainWindow();
    mw->_cfg = cfg;
    mw->_engine = engine;
    g_main = mw;

    mw->BuildRows();
    mw->UpdateLayout();

    // 直接把初始坐标算成主屏中央，窗口一出生就在中间，
    // 不依赖创建后再移动（那样偶尔会被系统摆到左上角/副屏）
    int cx = 0, cy = 0;
    PrimaryCentered(mw->_w, mw->_h, cx, cy);

    DWORD style = WS_POPUP;
    mw->_hwnd = CreateWindowExW(0, kClass, L"灯！光！管！制！", style,
                                cx, cy, mw->_w, mw->_h,
                                nullptr, nullptr, GetModuleHandleW(nullptr), mw);
    if (!mw->_hwnd) { delete mw; return nullptr; }

    mw->ApplyRegion();

    HINSTANCE hi = GetModuleHandleW(nullptr);
    HICON ib = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(101), IMAGE_ICON, 0, 0, LR_DEFAULTSIZE | LR_SHARED);
    HICON is = (HICON)LoadImageW(hi, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED);
    if (ib) SendMessageW(mw->_hwnd, WM_SETICON, ICON_BIG, (LPARAM)ib);
    if (is) SendMessageW(mw->_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)is);

    SetTimer(mw->_hwnd, TIMER_FRAME, 16, FrameTimer);
    SetTimer(mw->_hwnd, TIMER_TICK, 200, TickTimer);
    return mw;
}

LRESULT CALLBACK MainWindow::WndProcStatic(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        MainWindow* self = (MainWindow*)cs->lpCreateParams;
        self->_hwnd = h;
        return DefWindowProcW(h, msg, wp, lp);
    }
    MainWindow* self = (MainWindow*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!self) return DefWindowProcW(h, msg, wp, lp);
    return self->WndProc(msg, wp, lp);
}

void CALLBACK MainWindow::FrameTimer(HWND, UINT, UINT_PTR, DWORD) {
    if (g_main) g_main->OnFrame();
}
void CALLBACK MainWindow::TickTimer(HWND, UINT, UINT_PTR, DWORD) {
    if (g_main) g_main->OnTick();
}

// ---------- 数据 ----------
void MainWindow::BuildRows() {
    _rows.clear();
    for (size_t i = 0; i < _cfg->rules.size(); ++i) {
        RowUI r;
        r.rule = _cfg->rules[i];
        r.uid = _nextUid++;
        r.toggleP = r.rule.enabled ? 1.f : 0.f;
        r.toggleTarget = r.rule.enabled;
        if (r.rule.action == 1) {
            int b = r.rule.brightness < 0 ? 100 : ClampBrightness(r.rule.brightness);
            r.sliderP = (float)(b - 1) / 99.f;
        }
        _rows.push_back(r);
    }
    _toggleMasterTarget = _cfg->masterOn;      _toggleMaster = _cfg->masterOn ? 1.f : 0.f;
    _toggleMinTarget    = _cfg->minimizeToTaskbar; _toggleMin = _cfg->minimizeToTaskbar ? 1.f : 0.f;
    // 自启以注册表为准：配置可能被手改，或者 exe 换了位置
    AutoStart::RefreshPathIfEnabled();   // exe 被挪走时，把注册表里的旧路径纠正过来
    bool regAutoStart = AutoStart::IsEnabled();
    if (regAutoStart != _cfg->runAtStartup) {
        _cfg->runAtStartup = regAutoStart;
        _autoStartDirty = true;
    }
    _toggleStartTarget  = _cfg->runAtStartup;  _toggleStart = _cfg->runAtStartup ? 1.f : 0.f;
    _toggleSilentTarget = _cfg->silentStart;   _toggleSilent = _cfg->silentStart ? 1.f : 0.f;
    RecalcOverlap();
    if (_autoStartDirty) {
        _autoStartDirty = false;
        ScheduleSave();
    }
}

void MainWindow::UpdateLayout() {
    _w = Theme::S((float)Theme::WinW);
    _padL = Theme::S(Theme::TopPadL);
    _padR = Theme::S(Theme::TopPadR);
    _topH  = Theme::S(Theme::TopPadT + Theme::WinBtnD + Theme::LineGap + 20.f + Theme::TopPadB);
    _headY = _topH;
    _listY = _headY + Theme::S(Theme::HeadH);

    // 高度固定为三行空间：规则不足三行时留白，不缩窗口
    _listH = (int)Theme::MaxRows * Theme::S(Theme::RowH);
    _addY  = _listY + _listH;
    _footY = _addY + Theme::S(Theme::AddH);

    int inner = _w - 2;
    _colEn     = _padL;
    _colTime   = _colEn + Theme::S(Theme::ColEn);
    _colAction = _colTime + Theme::S(Theme::ColTime);
    _colAct    = inner - _padR - Theme::S(Theme::ColAct);   // 删除按钮列
    _colParam  = _colAction + Theme::S(Theme::ColAction);   // 参数设置列起点
    _colIdle   = _colParam;

    for (size_t i = 0; i < _rows.size(); ++i) {
        float ty = (float)(_listY + (int)i * Theme::S(Theme::RowH));
        _rows[i].ty = ty;
        if (_rows[i].firstLayout) { _rows[i].y = ty; _rows[i].firstLayout = false; }
    }

    _h = _footY + Theme::S(Theme::FootPadT + Theme::FootRowH * 3 + Theme::FootPadB) + 2;

    ClampScroll();
    if (_hwnd) {
        SetWindowPos(_hwnd, nullptr, 0, 0, _w, _h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        ApplyRegion();
    }
}

void MainWindow::CenterOnScreen() {
    int x = 0, y = 0;
    PrimaryCentered(_w, _h, x, y);
    SetWindowPos(_hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void MainWindow::ReCenter() {
    // 显示前按当前鼠标所在屏再校一次位置，避免被系统摆到左上角
    CenterOnScreen();
}

void MainWindow::ApplyRegion() {
    HRGN rgn = CreateRoundRectRgn(0, 0, _w + 1, _h + 1,
                                  Theme::S((float)Theme::Radius) * 2,
                                  Theme::S((float)Theme::Radius) * 2);
    SetWindowRgn(_hwnd, rgn, TRUE);
}

void MainWindow::ClampScroll() {
    float content = (float)_rows.size() * Theme::S(Theme::RowH);
    float maxv = content - (float)_listH;
    if (maxv < 0) maxv = 0;
    if (_scrollT > maxv) _scrollT = maxv;
    if (_scrollT < 0) _scrollT = 0;
    if (_scroll > maxv) _scroll = maxv;
    if (_scroll < 0) _scroll = 0;
}

void MainWindow::Reorder() {
    if (_editRow >= 0) CommitEditIdle();

    // 排序会把行换位置，正在用浮层编辑的那一行要跟着走。
    // 用 uid 认人（索引会指到别的行上；取 Rule 地址也不行，stable_sort 会移动元素）
    int pickUid = -1;
    if (_pickRow >= 0 && _pickRow < (int)_rows.size()) pickUid = _rows[_pickRow].uid;

    // 按「完整在前 + 起始时间升序」稳定重排
    std::stable_sort(_rows.begin(), _rows.end(), [](const RowUI& a, const RowUI& b) {
        bool ca = Scheduler::IsComplete(a.rule);
        bool cb = Scheduler::IsComplete(b.rule);
        if (ca != cb) return ca;
        if (!ca) return false;
        return a.rule.startMinute < b.rule.startMinute;
    });

    if (pickUid >= 0) {
        for (size_t i = 0; i < _rows.size(); ++i)
            if (_rows[i].uid == pickUid) { _pickRow = (int)i; break; }
    }

    // FLIP：记录旧位置，布局后由 OnFrame 逼近
    for (size_t i = 0; i < _rows.size(); ++i) {
        float ty = (float)(_listY + (int)i * Theme::S(Theme::RowH));
        if (_rows[i].firstLayout) { _rows[i].y = ty; _rows[i].firstLayout = false; }
        _rows[i].ty = ty;
    }

    _cfg->rules.clear();
    for (size_t i = 0; i < _rows.size(); ++i) _cfg->rules.push_back(_rows[i].rule);

    RecalcOverlap();
    ScheduleSave();
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::RecalcOverlap() {
    for (size_t i = 0; i < _rows.size(); ++i) _rows[i].overlap = false;
    for (size_t i = 0; i < _rows.size(); ++i) {
        if (!_rows[i].rule.enabled) continue;
        for (size_t j = i + 1; j < _rows.size(); ++j) {
            if (!_rows[j].rule.enabled) continue;
            // 只有同类动作重叠才提示：关屏×关屏、亮度×亮度
            if (_rows[i].rule.action != _rows[j].rule.action) continue;
            if (Scheduler::Overlaps(_rows[i].rule, _rows[j].rule)) {
                _rows[i].overlap = true;
                _rows[j].overlap = true;
            }
        }
    }
}

// ---------- 矩形 ----------
RECT MainWindow::RowRect(int i) const {
    RECT r;
    r.left = 0;
    r.top = (LONG)lround((float)_listY + (float)i * Theme::S(Theme::RowH) - _scroll);
    r.right = _w;
    r.bottom = r.top + Theme::S(Theme::RowH);
    return r;
}

RECT MainWindow::ToggleRectAt(int cx, int cy) const {
    int w = Theme::S(Theme::ToggleW), h = Theme::S(Theme::ToggleH);
    RECT r = { cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2 };
    return r;
}

RECT MainWindow::MasterRect() const {
    int w = Theme::S(Theme::ToggleW), h = Theme::S(Theme::ToggleH);
    int x = _w - _padR - w;
    int cy = Theme::S(Theme::TopPadT + Theme::WinBtnD + Theme::LineGap + 10.f);
    RECT r = { x, cy - h / 2, x + w, cy + h / 2 };
    return r;
}

RECT MainWindow::WinBtnRect(int index) const {
    int d = Theme::S(Theme::WinBtnD);
    int gap = Theme::S(Theme::WinBtnGap);
    int cx = _w - _padR - d / 2 - index * (d + gap);
    int cy = Theme::S(Theme::TopPadT) + d / 2;
    RECT r = { cx - d / 2, cy - d / 2, cx + d / 2, cy + d / 2 };
    return r;
}

RECT MainWindow::RowToggleRect(int i) const {
    RECT rr = RowRect(i);
    int cx = _colEn + Theme::S(Theme::ColEn) / 2;
    int cy = (rr.top + rr.bottom) / 2;
    return ToggleRectAt(cx, cy);
}

RECT MainWindow::RowTimeRect(int i, int which) const {
    RECT rr = RowRect(i);
    int x = _colTime + which * (Theme::S(Theme::TimeW) + Theme::S(Theme::DashW));
    RECT r = { x, rr.top, x + Theme::S(Theme::TimeW), rr.bottom };
    return r;
}

RECT MainWindow::RowIdleRect(int i) const {
    RECT rr = RowRect(i);
    RECT r = { _colParam, rr.top, _colAct, rr.bottom };
    return r;
}

int MainWindow::ParamCx(int) const {
    return _colParam + (_colAct - _colParam) / 2;
}

RECT MainWindow::RowActionRect(int i) const {
    RECT rr = RowRect(i);
    int w = Theme::S(Theme::ActionBoxW);
    int h = Theme::S(Theme::ActionBoxH);
    int cx = _colAction + Theme::S(Theme::ColAction) / 2;
    int cy = rr.top + (rr.bottom - rr.top) / 2;
    RECT r = { cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2 };
    return r;
}

RECT MainWindow::RowSliderRect(int i) const {
    RECT rr = RowRect(i);
    int w = Theme::S(Theme::SliderW);
    int pw = Theme::S(Theme::PctW);
    int gap = Theme::S(6.f);
    int total = w + gap + pw;
    int left = ParamCx(i) - total / 2;
    int cy = rr.top + (rr.bottom - rr.top) / 2;
    RECT r = { left, cy - Theme::S(10.f), left + w, cy + Theme::S(10.f) };
    return r;
}

RECT MainWindow::RowPctRect(int i) const {
    RECT rr = RowRect(i);
    int w = Theme::S(Theme::SliderW);
    int pw = Theme::S(Theme::PctW);
    int gap = Theme::S(6.f);
    int total = w + gap + pw;
    int left = ParamCx(i) - total / 2 + w + gap;
    RECT r = { left, rr.top, left + pw, rr.bottom };
    return r;
}

RECT MainWindow::MenuRect() const {
    if (_menuRow < 0 || _menuRow >= (int)_rows.size()) return RECT{ 0, 0, 0, 0 };
    RECT ar = RowActionRect(_menuRow);
    int w = Theme::S(Theme::ActionBoxW) + Theme::S(8.f);
    int itemH = Theme::S(28.f);
    int pad = Theme::S(4.f);
    int left = ar.left - Theme::S(4.f);
    int top = ar.bottom + Theme::S(3.f);
    RECT r = { left, top, left + w, top + pad * 2 + itemH * 2 };
    return r;
}

RECT MainWindow::MenuItemRect(int idx) const {
    RECT m = MenuRect();
    int itemH = Theme::S(28.f);
    int pad = Theme::S(4.f);
    RECT r = { m.left + pad, m.top + pad + idx * itemH, m.right - pad, m.top + pad + (idx + 1) * itemH };
    return r;
}

RECT MainWindow::RowDelRect(int i) const {
    RECT rr = RowRect(i);
    RECT r = { _colAct, rr.top, _colAct + Theme::S(Theme::ColAct), rr.bottom };
    return r;
}

RECT MainWindow::AddRect() const {
    int bw = Theme::S(120.f);
    int left = (_w - bw) / 2;
    RECT r = { left,
               _addY + Theme::S(6.f),
               left + bw,
               _addY + Theme::S(6.f) + Theme::S(Theme::AddH) - Theme::S(12.f) };
    return r;
}

RECT MainWindow::FootToggleRect(int i) const {
    int w = Theme::S(Theme::ToggleW), h = Theme::S(Theme::ToggleH);
    int x = _w - _padR - w;
    int cy = _footY + Theme::S(Theme::FootPadT) + i * Theme::S(Theme::FootRowH) + Theme::S(Theme::FootRowH) / 2;
    RECT r = { x, cy - h / 2, x + w, cy + h / 2 };
    return r;
}

// ---------- 字体缓存 ----------
struct FontEntry { const wchar_t* family; float px; int style; Font* font; };
static FontEntry g_fonts[24];
static int g_fontCount = 0;

static Font* GetFont(const wchar_t* family, float px, int style) {
    for (int i = 0; i < g_fontCount; ++i)
        if (g_fonts[i].family == family && g_fonts[i].px == px && g_fonts[i].style == style)
            return g_fonts[i].font;
    if (g_fontCount >= 24) return g_fonts[0].font;
    float ptz = px * 0.75f * Theme::g_scale;
    Font* f = new Font(family, ptz, style, UnitPoint);
    g_fonts[g_fontCount].family = family;
    g_fonts[g_fontCount].px = px;
    g_fonts[g_fontCount].style = style;
    g_fonts[g_fontCount].font = f;
    ++g_fontCount;
    return f;
}

#define F_CN(px, st) GetFont(FONT_CN, px, st)
#define F_EN(px, st) GetFont(FONT_EN, px, st)

// ---------- 绘制 ----------
void MainWindow::Draw(HDC hdc) {
    if (!_memDC || _memW != _w || _memH != _h) {
        if (_memBmp) { DeleteObject(_memBmp); _memBmp = nullptr; }
        if (_memDC) { DeleteDC(_memDC); _memDC = nullptr; }
        _memDC = CreateCompatibleDC(hdc);
        BITMAPINFO bmi = {};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = _w;
        bmi.bmiHeader.biHeight = -_h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        _memBmp = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        SelectObject(_memDC, _memBmp);
        _memW = _w; _memH = _h;
    }

    {
        Graphics g(_memDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);

        SolidBrush bg(Color(255, 255, 255, 255));
        g.FillRectangle(&bg, 0, 0, _w, _h);

        DrawTop(g, _w);      // 见下方重载
        DrawHead(g);
        DrawRows(g);
        DrawAdd(g);
        DrawFoot(g);
        DrawActionMenu(g);   // 下拉菜单必须画在最上层
    }
    BitBlt(hdc, 0, 0, _w, _h, _memDC, 0, 0, SRCCOPY);
}

void MainWindow::DrawToggle(Graphics& g, RECT r, float p) {
    float w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
    if (w <= 0 || h <= 0) return;

    int r0 = GetRValue(Theme::Off), g0 = GetGValue(Theme::Off), b0 = GetBValue(Theme::Off);
    int r1 = GetRValue(Theme::Ink), g1 = GetGValue(Theme::Ink), b1 = GetBValue(Theme::Ink);
    int rr = (int)(r0 + (r1 - r0) * p);
    int gg = (int)(g0 + (g1 - g0) * p);
    int bb = (int)(b0 + (b1 - b0) * p);

    int rad = (int)(h / 2.f + 0.5f);
    FillRound(g, r, rad, Color(255, (BYTE)rr, (BYTE)gg, (BYTE)bb));

    float knob = h - Theme::S(4.f);
    float travel = w - knob - Theme::S(4.f);
    float kx = (float)r.left + Theme::S(2.f) + travel * p;
    float ky = (float)r.top + Theme::S(2.f);
    SolidBrush kb(Color(255, 255, 255, 255));
    g.FillEllipse(&kb, kx, ky, knob, knob);
}

void MainWindow::DrawWindowBtn(Graphics& g, int index, RECT r, bool isClose, bool hover) {
    bool isHot = isClose ? (_hot == Hot::Close) : (_hot == Hot::Min);
    (void)hover;

    Color fill = Color(255,
                       GetRValue(isHot ? Theme::BtnHover : Theme::BtnBg),
                       GetGValue(isHot ? Theme::BtnHover : Theme::BtnBg),
                       GetBValue(isHot ? Theme::BtnHover : Theme::BtnBg));
    Color line = isHot ? Color(255, 0xDE, 0xDE, 0xDE) : Color(255, 0xEC, 0xEC, 0xEC);
    Color fg = isHot ? Color(255, 0x11, 0x11, 0x11) : Color(255, 0x8A, 0x8A, 0x8A);

    SolidBrush b(fill);
    Pen pen(line, 1.f);
    g.FillEllipse(&b, (float)r.left + 0.5f, (float)r.top + 0.5f,
                  (float)(r.right - r.left) - 1.f, (float)(r.bottom - r.top) - 1.f);
    g.DrawEllipse(&pen, (float)r.left + 0.5f, (float)r.top + 0.5f,
                  (float)(r.right - r.left) - 1.f, (float)(r.bottom - r.top) - 1.f);

    float cx = (r.left + r.right) / 2.f;
    float cy = (r.top + r.bottom) / 2.f;
    float half = Theme::S(6.f);
    Pen ip(fg, 1.2f * Theme::g_scale);
    ip.SetStartCap(LineCapRound);
    ip.SetEndCap(LineCapRound);
    if (isClose) {
        g.DrawLine(&ip, cx - half, cy - half, cx + half, cy + half);
        g.DrawLine(&ip, cx + half, cy - half, cx - half, cy + half);
    } else {
        g.DrawLine(&ip, cx - half, cy, cx + half, cy);
    }
}

void MainWindow::DrawTop(Graphics& g, int w) {
    int topY = Theme::S(Theme::TopPadT);
    int titleH = Theme::S(28.f);

    // ---- 第一行：标题 + 英文名 + by susa ----
    Font* fTitle = F_CN(21.f, FontStyleBold);
    Font* fEn    = F_EN(10.f, FontStyleRegular);
    Font* fBy    = F_EN(10.f, FontStyleRegular);

    const wchar_t* title = L"灯！光！管！制！";
    RectF tb;
    g.MeasureString(title, -1, fTitle, PointF(0, 0), &tb);
    Text(g, title, fTitle, Color(255, 0x11, 0x11, 0x11),
         (float)_padL, (float)topY, tb.Width + 8.f, (float)titleH);

    float x = (float)_padL + tb.Width - 6.f;
    const wchar_t* en = L"SCREEN AUTO-OFF";
    RectF eb;
    g.MeasureString(en, -1, fEn, PointF(0, 0), &eb);
    Text(g, en, fEn, Color(255, 0xB4, 0xB4, 0xB4), x, (float)topY + 4.f, eb.Width + 6.f, (float)titleH);

    x += eb.Width + 4.f;
    Text(g, L"by susa", fBy, Color(255, 0xB4, 0xB4, 0xB4), x, (float)topY + 4.f, 60.f, (float)titleH);

    // ---- 第一行右：两个圆形按钮（左最小化、右关闭）----
    DrawWindowBtn(g, 1, WinBtnRect(1), false, false);
    DrawWindowBtn(g, 0, WinBtnRect(0), true, false);

    // ---- 第二行：副标题 + by susa / 状态 + 总开关 ----
    int row2Y = topY + Theme::S(Theme::WinBtnD) + Theme::S(Theme::LineGap);
    int row2H = Theme::S(20.f);

    Font* fSub = F_CN(11.f, FontStyleRegular);
    const wchar_t* sub = L"一款用于显示器自动息屏的控制面板";
    RectF sb;
    g.MeasureString(sub, -1, fSub, PointF(0, 0), &sb);
    Text(g, sub, fSub, Color(255, 0x8A, 0x8A, 0x8A),
         (float)_padL, (float)row2Y, sb.Width + 8.f, (float)row2H);

    RECT mr = MasterRect();
    int statusRight = mr.left - Theme::S(10.f);
    Font* fStatus = F_CN(10.f, FontStyleRegular);
    const wchar_t* st = L"";
    Engine::Status es = LocalStatus();
    switch (es) {
        case Engine::MasterOff:   st = L"总开关关闭"; break;
        case Engine::OutOfWindow: st = L"未在时段内"; break;
        case Engine::Active:      st = L"生效中";     break;
    }
    Text(g, st, fStatus, Color(255, 0x8A, 0x8A, 0x8A),
         0.f, (float)row2Y + 2.f, (float)statusRight, (float)row2H, StringAlignmentFar);

    DrawToggle(g, mr, _toggleMaster);
}

void MainWindow::DrawHead(Graphics& g) {
    Font* f = F_CN(11.f, FontStyleRegular);
    Color c(255, 0x8A, 0x8A, 0x8A);
    float y = (float)_headY;
    float h = (float)Theme::S(Theme::HeadH);

    float enCx = (float)_colEn + (float)Theme::S(Theme::ColEn) / 2.f;
    Text(g, L"启用", f, c, enCx - Theme::S(60.f), y, Theme::S(120.f), h, StringAlignmentCenter);

    float timeCx = (float)_colTime + (float)Theme::S(Theme::TimeW * 2.f + Theme::DashW) / 2.f;
    Text(g, L"生效时段", f, c, timeCx - Theme::S(60.f), y, Theme::S(120.f), h, StringAlignmentCenter);

    float actCx = (float)_colAction + (float)Theme::S(Theme::ColAction) / 2.f;
    Text(g, L"执行动作", f, c, actCx - Theme::S(60.f), y, Theme::S(120.f), h, StringAlignmentCenter);

    float parCx = (float)_colParam + (float)(_colAct - _colParam) / 2.f;
    Text(g, L"参数设置", f, c, parCx - Theme::S(60.f), y, Theme::S(120.f), h, StringAlignmentCenter);

    HLine(g, 0, _w, _headY + Theme::S(Theme::HeadH), Color(255, 0xE5, 0xE5, 0xE5));
}

void MainWindow::DrawRows(Graphics& g) {
    if (_rows.empty()) {
        Font* f = F_CN(12.f, FontStyleRegular);
        Text(g, L"暂无规则，点击下方添加", f, Color(255, 0x8A, 0x8A, 0x8A),
             0.f, (float)_listY, (float)_w, (float)Theme::S(Theme::RowH), StringAlignmentCenter);
        return;
    }

    GraphicsState st = g.Save();
    g.SetClip(Rect(0, _listY, _w, _listH));

    for (size_t i = 0; i < _rows.size(); ++i) {
        RowUI& r = _rows[i];
        int y = (int)lround(r.y - _scroll);
        if (y + Theme::S(Theme::RowH) < _listY || y > _listY + _listH) continue;
        DrawRow(g, (int)i, r, y);
    }

    for (size_t i = 1; i < _rows.size(); ++i) {
        int ly = (int)lround((float)_listY + (float)i * Theme::S(Theme::RowH) - _scroll);
        HLine(g, 0, _w, ly, Color(255, 0xE5, 0xE5, 0xE5));
    }

    g.Restore(st);
}

void MainWindow::DrawRow(Graphics& g, int index, RowUI& r, int y) {
    int h = Theme::S(Theme::RowH);
    bool disabled = !r.rule.enabled;

    Font* fTime = F_EN(13.f, FontStyleRegular);
    Font* fNum  = F_EN(13.f, FontStyleRegular);
    Font* fUnit = F_CN(11.f, FontStyleRegular);
    Font* fWarn = F_CN(11.f, FontStyleRegular);

    Color timeColor = disabled ? Color(255, 0xC4, 0xC4, 0xC4) : Color(255, 0x11, 0x11, 0x11);
    Color inkColor  = disabled ? Color(255, 0xB4, 0xB4, 0xB4) : Color(255, 0x11, 0x11, 0x11);
    Color numColor  = disabled ? Color(255, 0xC4, 0xC4, 0xC4) : Color(255, 0x11, 0x11, 0x11);

    // 启用开关
    RECT tr = RowToggleRect(index);
    DrawToggle(g, tr, r.toggleP);

    // 起始时间 / 破折号 / 截止时间
    for (int w = 0; w < 2; ++w) {
        int v = (w == 0) ? r.rule.startMinute : r.rule.endMinute;
        RECT rr = RowTimeRect(index, w);
        if (v < 0) {
            Text(g, L"--:--", fTime, Color(255, 0xC4, 0xC4, 0xC4),
                 (float)rr.left, (float)y, (float)(rr.right - rr.left), (float)h, StringAlignmentCenter);
        } else {
            wchar_t buf[8];
            swprintf(buf, 8, L"%02d:%02d", v / 60, v % 60);
            Text(g, buf, fTime, timeColor,
                 (float)rr.left, (float)y, (float)(rr.right - rr.left), (float)h, StringAlignmentCenter);
        }
    }
    {
        int dx = _colTime + Theme::S(Theme::TimeW);
        int dw = Theme::S(Theme::DashW);
        Text(g, L"—", fTime, Color(255, 0xD4, 0xD4, 0xD4),
             (float)dx, (float)y, (float)dw, (float)h, StringAlignmentCenter);
    }

    // 重叠提示（同动作才算；关屏红、亮度黄）
    if (r.overlap) {
        int tx = _colTime + Theme::S(Theme::TimeW * 2.f + Theme::DashW) + Theme::S(8.f);
        Color wc = (r.rule.action == 0) ? Color(255, 0xD9, 0x30, 0x25) : Color(255, 0xC9, 0x97, 0x00);
        Text(g, L"时间段重叠", fWarn, wc, (float)tx, (float)y, Theme::S(88.f), (float)h);
    }

    // 执行动作下拉框
    {
        RECT ar = RowActionRect(index);
        bool hover = (_hot == Hot::RowAction && _hotRow == index) || _menuRow == index;
        FillRound(g, ar, Theme::S(6.f), Color(255, 255, 255, 255));
        StrokeRound(g, ar, Theme::S(6.f),
                    (hover || _menuRow == index) ? Color(255, 0x11, 0x11, 0x11) : Color(255, 0xE5, 0xE5, 0xE5), 1.f);

        Font* fAct = F_CN(12.f, FontStyleRegular);
        const wchar_t* txt = (r.rule.action == 0) ? L"关闭屏幕" : L"调整亮度";
        Text(g, txt, fAct, inkColor, (float)ar.left + Theme::S(8.f), (float)ar.top,
             (float)(ar.right - ar.left) - Theme::S(24.f), (float)(ar.bottom - ar.top));

        float ax = (float)ar.right - Theme::S(13.f);
        float ay = (float)(ar.top + ar.bottom) / 2.f;
        Pen p(Color(255, 0x8A, 0x8A, 0x8A), 1.2f * Theme::g_scale);
        p.SetStartCap(LineCapRound); p.SetEndCap(LineCapRound);
        if (_menuRow == index) {   // 展开时箭头朝上
            g.DrawLine(&p, ax - Theme::S(3.f), ay + Theme::S(1.5f), ax, ay - Theme::S(1.5f));
            g.DrawLine(&p, ax, ay - Theme::S(1.5f), ax + Theme::S(3.f), ay + Theme::S(1.5f));
        } else {
            g.DrawLine(&p, ax - Theme::S(3.f), ay - Theme::S(1.5f), ax, ay + Theme::S(1.5f));
            g.DrawLine(&p, ax, ay + Theme::S(1.5f), ax + Theme::S(3.f), ay - Theme::S(1.5f));
        }
    }

    // 参数设置
    if (r.rule.action == 0) {
        // ---- 关闭屏幕：空闲阈值 N 分钟 ----
        float idleCx = (float)ParamCx(index);
        if (_editRow == index) {
            int bw = Theme::S(64.f), bh = Theme::S(26.f);
            RECT br = { (int)(idleCx - bw / 2.f), y + Theme::S(9.f),
                        (int)(idleCx + bw / 2.f), y + Theme::S(9.f) + bh };
            FillRound(g, br, Theme::S(5.f), Color(255, 255, 255, 255));
            StrokeRound(g, br, Theme::S(5.f), Color(255, 0xD0, 0xD0, 0xD0), 1.f);

            const wchar_t* shown = _editText.empty() ? L"" : _editText.c_str();
            Text(g, shown, fNum, Color(255, 0x11, 0x11, 0x11),
                 (float)br.left + Theme::S(8.f), (float)br.top,
                 (float)(br.right - br.left) - Theme::S(16.f), (float)bh);

            RectF mb;
            g.MeasureString(shown, -1, fNum, PointF(0, 0), &mb);
            float cx = (float)br.left + Theme::S(8.f) + (_editText.empty() ? 0.f : mb.Width) + 1.f;
            Pen cp(Color(255, 0x11, 0x11, 0x11), 1.f);
            g.DrawLine(&cp, cx, (float)br.top + Theme::S(5.f), cx, (float)br.bottom - Theme::S(5.f));
        } else {
            const wchar_t* label = L"空闲阈值";
            wchar_t buf[16];
            swprintf(buf, 16, L"%d", ClampIdle(r.rule.idleMinutes));
            const wchar_t* unit = L"分钟";

            Font* fLab = F_CN(11.f, FontStyleRegular);
            RectF lb, nb, ub;
            g.MeasureString(label, -1, fLab, PointF(0, 0), &lb);
            g.MeasureString(buf, -1, fNum, PointF(0, 0), &nb);
            g.MeasureString(unit, -1, fUnit, PointF(0, 0), &ub);
            float gap = (float)Theme::S(4.f);
            float totalW = lb.Width + gap + nb.Width + gap + ub.Width;
            float leftX = idleCx - totalW / 2.f;

            Color labColor = disabled ? Color(255, 0xC4, 0xC4, 0xC4) : Color(255, 0x8A, 0x8A, 0x8A);
            Color unitColor = Color(255, 0x8A, 0x8A, 0x8A);

            Text(g, label, fLab, labColor, leftX, (float)y, lb.Width + 2.f, (float)h);
            Text(g, buf, fNum, numColor, leftX + lb.Width + gap, (float)y, nb.Width + 2.f, (float)h);
            Text(g, unit, fUnit, unitColor, leftX + lb.Width + gap + nb.Width + gap, (float)y, ub.Width + 2.f, (float)h);
        }
    } else {
        // ---- 调整亮度：滑块 + 百分比 ----
        RECT sr = RowSliderRect(index);
        float p = r.sliderP;
        if (p < 0.f) p = 0.f;
        if (p > 1.f) p = 1.f;

        float cy = (float)y + (float)h / 2.f;
        float trackH = Theme::S(3.f);
        RectF track((float)sr.left, cy - trackH / 2.f, (float)(sr.right - sr.left), trackH);
        FillRoundF(g, track, trackH / 2.f, Color(255, 0xD4, 0xD4, 0xD4));
        if (p > 0.001f) {
            RectF fill(track.X, track.Y, track.Width * p, track.Height);
            FillRoundF(g, fill, trackH / 2.f, disabled ? Color(255, 0xC4, 0xC4, 0xC4) : Color(255, 0x11, 0x11, 0x11));
        }
        float knobD = Theme::S(12.f);
        float kx = track.X + track.Width * p - knobD / 2.f;
        RectF knob(kx, cy - knobD / 2.f, knobD, knobD);
        {
            SolidBrush wb(Color(255, 255, 255, 255));
            g.FillEllipse(&wb, knob);
            float bw = r.sliderDrag ? 1.6f : 1.2f;
            Pen kp(disabled ? Color(255, 0xC4, 0xC4, 0xC4) : Color(255, 0x11, 0x11, 0x11), bw * Theme::g_scale);
            g.DrawEllipse(&kp, knob);
        }

        // 百分比
        RECT pr = RowPctRect(index);
        int pctVal = (int)lround(1.f + p * 99.f);
        if (pctVal < 1) pctVal = 1;
        if (pctVal > 100) pctVal = 100;

        if (_briRow == index) {
            RECT br = pr;
            InflateRect(&br, -Theme::S(0.f), -Theme::S(9.f));
            br.right -= Theme::S(11.f);
            FillRound(g, br, Theme::S(5.f), Color(255, 255, 255, 255));
            StrokeRound(g, br, Theme::S(5.f), Color(255, 0x11, 0x11, 0x11), 1.f);
            const wchar_t* shown = _briText.empty() ? L"" : _briText.c_str();
            Text(g, shown, fNum, Color(255, 0x11, 0x11, 0x11),
                 (float)br.left + Theme::S(5.f), (float)br.top,
                 (float)(br.right - br.left) - Theme::S(4.f), (float)(br.bottom - br.top));
            RectF mb;
            g.MeasureString(shown, -1, fNum, PointF(0, 0), &mb);
            float cx = (float)br.left + Theme::S(5.f) + (_briText.empty() ? 0.f : mb.Width) + 1.f;
            Pen cp(Color(255, 0x11, 0x11, 0x11), 1.f);
            g.DrawLine(&cp, cx, (float)br.top + Theme::S(5.f), cx, (float)br.bottom - Theme::S(5.f));
            Text(g, L"%", fUnit, Color(255, 0x8A, 0x8A, 0x8A),
                 (float)br.right + Theme::S(2.f), (float)y, Theme::S(12.f), (float)h);
        } else {
            wchar_t buf[16];
            swprintf(buf, 16, L"%d%%", pctVal);
            Text(g, buf, fNum, disabled ? Color(255, 0xC4, 0xC4, 0xC4) : Color(255, 0x11, 0x11, 0x11),
                 (float)pr.left, (float)y, (float)(pr.right - pr.left), (float)h, StringAlignmentCenter);
        }
    }

    // 删除按钮（悬停淡入）
    if (r.delP > 0.02f) {
        int a = (int)(r.delP * 255.f);
        float cx = (float)(_colAct + Theme::S(Theme::ColAct) / 2);
        float cy = (float)(y + h / 2);
        float half = Theme::S(4.f);
        Pen p(Color((BYTE)a, 0x8A, 0x8A, 0x8A), 1.2f * Theme::g_scale);
        p.SetStartCap(LineCapRound);
        p.SetEndCap(LineCapRound);
        g.DrawLine(&p, cx - half, cy - half, cx + half, cy + half);
        g.DrawLine(&p, cx + half, cy - half, cx - half, cy + half);
    }

    // 禁用行：白色半透明遮罩
    if (disabled) {
        SolidBrush veil(Color(58, 255, 255, 255));
        g.FillRectangle(&veil, 0, y, _w, h);
    }
}

void MainWindow::DrawAdd(Graphics& g) {
    HLine(g, 0, _w, _addY, Color(255, 0xE5, 0xE5, 0xE5));

    RECT ar = AddRect();
    RectF hl((float)ar.left, (float)ar.top,
             (float)(ar.right - ar.left), (float)(ar.bottom - ar.top));
    if (_hot == Hot::Add) {
        SolidBrush bg(Color(255, 0xF0, 0xF0, 0xF0));
        GraphicsPath path;
        RoundPath(path, hl, Theme::S(6.f));
        g.FillPath(&bg, &path);
    }

    Font* f = F_CN(12.f, FontStyleRegular);
    Text(g, L"+ 添加规则", f, Color(255, 0x11, 0x11, 0x11),
         hl.X, hl.Y, hl.Width, hl.Height, StringAlignmentCenter);
}

void MainWindow::DrawActionMenu(Graphics& g) {
    if (_menuRow < 0 || _menuRow >= (int)_rows.size()) return;
    RECT m = MenuRect();

    // 阴影（两层半透明，模拟 0 8px 24px）
    {
        RectF s1((float)m.left + 1.f, (float)m.top + 2.f,
                 (float)(m.right - m.left), (float)(m.bottom - m.top));
        FillRoundF(g, s1, Theme::S(7.f), Color(16, 0, 0, 0));
        RectF s2((float)m.left, (float)m.top + 1.f,
                 (float)(m.right - m.left), (float)(m.bottom - m.top));
        FillRoundF(g, s2, Theme::S(7.f), Color(16, 0, 0, 0));
    }

    FillRound(g, m, Theme::S(6.f), Color(255, 255, 255, 255));
    StrokeRound(g, m, Theme::S(6.f), Color(255, 0xE5, 0xE5, 0xE5), 1.f);

    Font* f = F_CN(12.f, FontStyleRegular);
    for (int i = 0; i < 2; ++i) {
        RECT ir = MenuItemRect(i);
        int act = (i == 0) ? 0 : 1;
        bool sel = (_rows[_menuRow].rule.action == act);
        bool hov = (_hot == Hot::MenuItem && _hotRow == i);

        RectF rf((float)ir.left, (float)ir.top,
                 (float)(ir.right - ir.left), (float)(ir.bottom - ir.top));

        if (sel) {
            FillRoundF(g, rf, Theme::S(4.f), Color(255, 0x11, 0x11, 0x11));
        } else if (hov) {
            FillRoundF(g, rf, Theme::S(4.f), Color(255, 0xF0, 0xF0, 0xF0));
        }

        const wchar_t* txt = (act == 0) ? L"关闭屏幕" : L"调整亮度";
        Text(g, txt, f, sel ? Color(255, 255, 255, 255) : Color(255, 0x11, 0x11, 0x11),
             rf.X + Theme::S(8.f), rf.Y, rf.Width - Theme::S(8.f), rf.Height);
    }
}

void MainWindow::DrawFoot(Graphics& g) {
    Font* f  = F_CN(12.f, FontStyleRegular);
    Font* f2 = F_CN(11.f, FontStyleRegular);
    int rowH = Theme::S(Theme::FootRowH);

    const wchar_t* labels[3] = { L"关闭时最小化到任务栏", L"开机自动启动", L"静默启动" };
    for (int i = 0; i < 3; ++i) {
        int y = _footY + Theme::S(Theme::FootPadT) + i * rowH;
        Text(g, labels[i], f, Color(255, 0x11, 0x11, 0x11),
             (float)_padL, (float)y, Theme::S(240.f), (float)rowH);

        if (i == 2) {
            RectF lb;
            g.MeasureString(labels[2], -1, f, PointF(0, 0), &lb);
            Text(g, L"启动时不显示主窗口", f2, Color(255, 0x8A, 0x8A, 0x8A),
                 (float)_padL + lb.Width + Theme::S(8.f), (float)y, Theme::S(160.f), (float)rowH);
        }

        float p = (i == 0) ? _toggleMin : (i == 1) ? _toggleStart : _toggleSilent;
        DrawToggle(g, FootToggleRect(i), p);
    }
}

// ---------- 命中测试 ----------
static bool PtIn(const RECT& r, POINT p) {
    return p.x >= r.left && p.x < r.right && p.y >= r.top && p.y < r.bottom;
}

void MainWindow::HitTest(POINT pt, Hot& hot, int& row) {
    hot = Hot::None;
    row = -1;

    // 下拉菜单展开时优先命中（画在最上层）
    if (_menuRow >= 0 && _menuRow < (int)_rows.size()) {
        RECT mm = MenuRect();
        if (PtIn(mm, pt)) {
            for (int i = 0; i < 2; ++i) {
                if (PtIn(MenuItemRect(i), pt)) { hot = Hot::MenuItem; row = i; return; }
            }
            row = _menuRow;   // 菜单留白处，吞掉
            return;
        }
    }

    RECT rb0 = WinBtnRect(0);
    RECT rb1 = WinBtnRect(1);
    if (PtIn(rb0, pt)) { hot = Hot::Close; return; }
    if (PtIn(rb1, pt)) { hot = Hot::Min; return; }

    RECT mr = MasterRect();
    RECT mri = mr; InflateRect(&mri, Theme::S(4.f), Theme::S(8.f));
    if (PtIn(mri, pt)) { hot = Hot::Master; return; }

    for (int i = 0; i < 3; ++i) {
        RECT fr = FootToggleRect(i);
        RECT fi = fr; InflateRect(&fi, Theme::S(4.f), Theme::S(6.f));
        if (PtIn(fi, pt)) {
            hot = (i == 0) ? Hot::FootMin : (i == 1) ? Hot::FootStart : Hot::FootSilent;
            return;
        }
    }

    if (pt.y >= _listY && pt.y < _listY + _listH) {
        int idx = (int)((pt.y + (int)lround(_scroll) - _listY) / Theme::S(Theme::RowH));
        if (idx >= 0 && idx < (int)_rows.size()) {
            row = idx;
            RECT rt = RowToggleRect(idx);
            RECT rti = rt; InflateRect(&rti, Theme::S(4.f), Theme::S(8.f));
            if (PtIn(rti, pt)) { hot = Hot::RowToggle; return; }

            RECT rd = RowDelRect(idx);
            RECT rdi = rd; InflateRect(&rdi, Theme::S(4.f), Theme::S(6.f));
            if (PtIn(rdi, pt)) { hot = Hot::RowDel; return; }

            RECT rs = RowTimeRect(idx, 0);
            if (PtIn(rs, pt)) { hot = Hot::RowTimeStart; return; }

            RECT re = RowTimeRect(idx, 1);
            if (PtIn(re, pt)) { hot = Hot::RowTimeEnd; return; }

            RECT ra = RowActionRect(idx);
            RECT rai = ra; InflateRect(&rai, Theme::S(2.f), Theme::S(4.f));
            if (PtIn(rai, pt)) { hot = Hot::RowAction; return; }

            if (_rows[idx].rule.action == 0) {
                RECT ri = RowIdleRect(idx);
                RECT rii = ri; InflateRect(&rii, Theme::S(2.f), Theme::S(6.f));
                if (PtIn(rii, pt)) { hot = Hot::RowIdle; return; }
            } else {
                RECT sr = RowSliderRect(idx);
                RECT sri = sr; InflateRect(&sri, Theme::S(6.f), Theme::S(10.f));
                if (PtIn(sri, pt)) { hot = Hot::RowSlider; return; }

                RECT pr = RowPctRect(idx);
                RECT pri = pr; InflateRect(&pri, Theme::S(2.f), Theme::S(6.f));
                if (PtIn(pri, pt)) { hot = Hot::RowPct; return; }
            }

            hot = Hot::None;
            return;
        }
    }

    if (PtIn(AddRect(), pt)) { hot = Hot::Add; return; }
}

// ---------- 消息 ----------
LRESULT MainWindow::WndProc(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_APP + 2: {
        ShowWindow(_hwnd, SW_SHOW);
        UpdateWindow(_hwnd);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(_hwnd, &ps);
        Draw(hdc);
        EndPaint(_hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };

        // 滑块拖动：跟手，只改本地值
        for (size_t i = 0; i < _rows.size(); ++i) {
            if (_rows[i].sliderDrag) { SliderFromX((int)i, pt.x); return 0; }
        }

        if (_dragging) {
            POINT cur; GetCursorPos(&cur);
            int dx = cur.x - _dragStart.x, dy = cur.y - _dragStart.y;
            RECT wr; GetWindowRect(_hwnd, &wr);
            SetWindowPos(_hwnd, nullptr, wr.left + dx, wr.top + dy, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            _dragStart = cur;
            return 0;
        }

        Hot hot; int row;
        HitTest(pt, hot, row);

        bool need = false;
        if (hot != _hot || row != _hotRow) {
            _hot = hot;
            _hotRow = row;
            for (int i = 0; i < (int)_rows.size(); ++i)
                _rows[i].delTarget = (row == i) ? 1.f : 0.f;
            HCURSOR cur = (hot == Hot::None) ? LoadCursorW(nullptr, IDC_ARROW)
                                             : LoadCursorW(nullptr, IDC_HAND);
            SetCursor(cur);
            need = true;
        }
        if (need) InvalidateRect(_hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_MOUSELEAVE: {
        TRACKMOUSEEVENT t = { sizeof(TRACKMOUSEEVENT), TME_LEAVE, _hwnd, 0 };
        TrackMouseEvent(&t);
        _hot = Hot::None;
        _hotRow = -1;
        for (size_t i = 0; i < _rows.size(); ++i) _rows[i].delTarget = 0.f;
        InvalidateRect(_hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        SetFocus(_hwnd);

        if (_editRow >= 0) {
            // 点别处先提交编辑器
            POINT p2 = pt;
            RECT ri = RowIdleRect(_editRow);
            RECT rii = ri; InflateRect(&rii, Theme::S(2.f), Theme::S(6.f));
            if (!PtIn(rii, p2)) CommitEditIdle();
        }

        if (_briRow >= 0) {
            // 点百分比输入框外先提交
            POINT p3 = pt;
            RECT pb = RowPctRect(_briRow);
            RECT pbi = pb; InflateRect(&pbi, Theme::S(2.f), Theme::S(6.f));
            if (!PtIn(pbi, p3)) CommitEditPct();
        }

        Hot hot; int row;
        HitTest(pt, hot, row);

        // 下拉菜单打开时，点菜单外先关掉菜单（点同一行的动作框除外，由 case 处理）
        if (_menuRow >= 0 && hot != Hot::MenuItem && hot != Hot::RowAction) {
            _menuRow = -1;
            InvalidateRect(_hwnd, nullptr, FALSE);
        }

        switch (hot) {
        case Hot::MenuItem:
            if (_menuRow >= 0) SetAction(_menuRow, row == 0 ? 0 : 1);
            return 0;
        case Hot::RowAction:
            if (row >= 0) {
                _menuRow = (row == _menuRow) ? -1 : row;
                InvalidateRect(_hwnd, nullptr, FALSE);
            }
            return 0;
        case Hot::RowSlider:
            if (row >= 0) {
                _rows[row].sliderDrag = true;
                SetCapture(_hwnd);
                SliderFromX(row, pt.x);
            }
            return 0;
        case Hot::RowPct:
            if (row >= 0) BeginEditPct(row);
            return 0;
        case Hot::Close:
            SendMessageW(_hwnd, WM_CLOSE, 0, 0);
            return 0;
        case Hot::Min:
            ShowWindow(_hwnd, SW_MINIMIZE);
            return 0;
        case Hot::Master:
            _cfg->masterOn = !_cfg->masterOn;
            _toggleMasterTarget = _cfg->masterOn;
            ScheduleSave();
            if (_engine) _engine->Tick();
            InvalidateRect(_hwnd, nullptr, FALSE);
            return 0;
        case Hot::Add:
            AddRow();
            return 0;
        case Hot::RowToggle:
            if (row >= 0 && row < (int)_rows.size()) {
                _rows[row].rule.enabled = !_rows[row].rule.enabled;
                _rows[row].toggleTarget = _rows[row].rule.enabled;
                SyncConfigFromRows();
                ScheduleSave();
                if (_engine) { _engine->SetConfig(*_cfg); _engine->Tick(); }
                InvalidateRect(_hwnd, nullptr, FALSE);
            }
            return 0;
        case Hot::RowDel:
            if (row >= 0) DeleteRow(row);
            return 0;
        case Hot::RowTimeStart:
            if (row >= 0) OpenPicker(row, 0);
            return 0;
        case Hot::RowTimeEnd:
            if (row >= 0) OpenPicker(row, 1);
            return 0;
        case Hot::RowIdle:
            if (row >= 0) BeginEditIdle(row);
            return 0;
        case Hot::FootMin:
            _cfg->minimizeToTaskbar = !_cfg->minimizeToTaskbar;
            _toggleMinTarget = _cfg->minimizeToTaskbar;
            ScheduleSave();
            InvalidateRect(_hwnd, nullptr, FALSE);
            return 0;
        case Hot::FootStart: {
            bool want = !AutoStart::IsEnabled();
            if (AutoStart::SetEnabled(want)) {
                _cfg->runAtStartup = want;
            } else {
                // 写注册表失败就别骗自己，开关保持原状
                _cfg->runAtStartup = AutoStart::IsEnabled();
            }
            _toggleStartTarget = _cfg->runAtStartup;
            ScheduleSave();
            InvalidateRect(_hwnd, nullptr, FALSE);
            return 0;
        }
        case Hot::FootSilent:
            _cfg->silentStart = !_cfg->silentStart;
            _toggleSilentTarget = _cfg->silentStart;
            ScheduleSave();
            InvalidateRect(_hwnd, nullptr, FALSE);
            return 0;
        default:
            break;
        }

        // 空白处：拖动窗口
        _dragging = true;
        GetCursorPos(&_dragStart);
        SetCapture(_hwnd);
        return 0;
    }

    case WM_LBUTTONUP: {
        if (_dragging) {
            _dragging = false;
            ReleaseCapture();
            return 0;
        }
        // 滑块松手：吸附到整数百分比并提交（拖动中只改本地值）
        bool wasDrag = false;
        for (auto& r : _rows) if (r.sliderDrag) wasDrag = true;
        if (wasDrag) {
            for (auto& r : _rows) {
                if (!r.sliderDrag) continue;
                r.sliderDrag = false;
                int pct = (int)lround(1.f + r.sliderP * 99.f);
                r.rule.brightness = ClampBrightness(pct);
                r.sliderP = (float)(r.rule.brightness - 1) / 99.f;
            }
            ReleaseCapture();
            SyncConfigFromRows();
            ScheduleSave();
            if (_engine) { _engine->SetConfig(*_cfg); _engine->Tick(); }
            InvalidateRect(_hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(_hwnd, &pt);
        int delta = GET_WHEEL_DELTA_WPARAM(wp);

        if (_editRow >= 0) return 0;

        Hot hot; int row;
        HitTest(pt, hot, row);

        if (hot == Hot::RowIdle && row >= 0) {
            int v = _rows[row].rule.idleMinutes + (delta > 0 ? 1 : -1);
            _rows[row].rule.idleMinutes = ClampIdle(v);
            SyncConfigFromRows();
            ScheduleSave();
            InvalidateRect(_hwnd, nullptr, FALSE);
        } else if (pt.y >= _listY && pt.y < _listY + _listH &&
                   (int)_rows.size() * Theme::S(Theme::RowH) > _listH) {
            _scrollT += (delta > 0 ? -1.f : 1.f) * Theme::S(Theme::RowH);
            ClampScroll();
            InvalidateRect(_hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_CHAR: {
        if (_briRow >= 0) {
            wchar_t ch = (wchar_t)wp;
            if (ch >= L'0' && ch <= L'9') {
                if (_briFresh) { _briText.clear(); _briFresh = false; }
                if (_briText.size() < 3) _briText.push_back(ch);
                InvalidateRect(_hwnd, nullptr, FALSE);
                return 0;
            }
            if (ch == VK_BACK) {
                if (!_briText.empty()) _briText.pop_back();
                InvalidateRect(_hwnd, nullptr, FALSE);
                return 0;
            }
            if (ch == VK_RETURN) { CommitEditPct(); return 0; }
            if (ch == VK_ESCAPE) { CancelEditPct(); return 0; }
            return 0;
        }
        if (_editRow < 0) break;
        wchar_t ch = (wchar_t)wp;
        if (ch >= L'0' && ch <= L'9') {
            if (_editFresh) { _editText.clear(); _editFresh = false; }
            if (_editText.size() < 3) _editText.push_back(ch);
            InvalidateRect(_hwnd, nullptr, FALSE);
            return 0;
        }
        if (ch == VK_BACK) {
            if (!_editText.empty()) _editText.pop_back();
            InvalidateRect(_hwnd, nullptr, FALSE);
            return 0;
        }
        if (ch == VK_RETURN) { CommitEditIdle(); return 0; }
        if (ch == VK_ESCAPE) { CancelEditIdle(); return 0; }
        return 0;
    }

    case WM_KEYDOWN: {
        if (_briRow >= 0 && wp == VK_ESCAPE) { CancelEditPct(); return 0; }
        if (_editRow >= 0 && wp == VK_ESCAPE) { CancelEditIdle(); return 0; }
        break;
    }

    case WM_CLOSE:
        CloseSettingsWindow();
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(_hwnd, msg, wp, lp);
}

// 设置窗口关闭：minimizeToTaskbar=true 只关自己（守护进程继续跑）；
// false 则连守护进程一起退出。
void MainWindow::CloseSettingsWindow() {
    if (_cfg && !_cfg->minimizeToTaskbar) {
        // 通知守护进程退出
        HANDLE h = OpenEventW(EVENT_MODIFY_STATE, FALSE, L"Local\\ScreenAutoOff.Quit");
        if (h) { SetEvent(h); CloseHandle(h); }
    }
    DestroyWindow(_hwnd);
}

// ---------- 动画与每秒 tick ----------
void MainWindow::OnFrame() {
    static ULONGLONG last = 0;
    ULONGLONG now = GetTickCount64();
    float dt = last ? (float)(now - last) / 1000.f : 0.016f;
    last = now;
    if (dt <= 0.f || dt > 0.25f) dt = 0.016f;

    bool dirty = false;

    // 四个全局开关
    struct T { float* p; bool* target; };
    T toggles[4] = {
        { &_toggleMaster, &_toggleMasterTarget },
        { &_toggleMin,    &_toggleMinTarget    },
        { &_toggleStart,  &_toggleStartTarget  },
        { &_toggleSilent, &_toggleSilentTarget },
    };
    for (auto& t : toggles) {
        float target = *t.target ? 1.f : 0.f;
        if (fabsf(*t.p - target) > 0.004f) {
            *t.p = Theme::Approach(*t.p, target, dt, Theme::DurToggle);
            dirty = true;
        } else if (*t.p != target) {
            *t.p = target;
            dirty = true;
        }
    }

    // 行动画
    for (auto& r : _rows) {
        float tt = r.toggleTarget ? 1.f : 0.f;
        if (fabsf(r.toggleP - tt) > 0.004f) {
            r.toggleP = Theme::Approach(r.toggleP, tt, dt, Theme::DurToggle);
            dirty = true;
        } else if (r.toggleP != tt) {
            r.toggleP = tt;
            dirty = true;
        }

        if (fabsf(r.y - r.ty) > 0.3f) {
            r.y = Theme::Approach(r.y, r.ty, dt, Theme::DurFlip);
            dirty = true;
        } else if (r.y != r.ty) {
            r.y = r.ty;
            dirty = true;
        }

        if (fabsf(r.delP - r.delTarget) > 0.01f) {
            r.delP = Theme::Approach(r.delP, r.delTarget, dt, Theme::DurFade);
            dirty = true;
        } else if (r.delP != r.delTarget) {
            r.delP = r.delTarget;
            dirty = true;
        }
    }

    if (fabsf(_scroll - _scrollT) > 0.3f) {
        _scroll = Theme::Approach(_scroll, _scrollT, dt, Theme::DurScroll);
        dirty = true;
    } else if (_scroll != _scrollT) {
        _scroll = _scrollT;
        dirty = true;
    }

    if (dirty && _hwnd) InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::OnTick() {
    if (_savePending && GetTickCount() >= _saveDue) SaveNow();

    // 界面改动（总开关、规则）先同步到配置对象
    if (_cfg) SyncConfigFromRows();

    if (_engine) {
        _engine->SetConfig(*_cfg);
        _engine->Tick();
    }

    // 状态文字只在变化时重绘，避免每秒整窗刷新
    Engine::Status now = LocalStatus();
    if (now != _lastStatus) {
        _lastStatus = now;
        RefreshStatus();
    }
}

Engine::Status MainWindow::LocalStatus() const {
    if (_engine) return _engine->CurrentStatus();
    if (!_cfg || !_cfg->masterOn) return Engine::MasterOff;

    SYSTEMTIME st;
    GetLocalTime(&st);
    int nowMin = st.wHour * 60 + st.wMinute;
    Scheduler::EvalResult ev = Scheduler::Evaluate(*_cfg, nowMin);
    return ev.any() ? Engine::Active : Engine::OutOfWindow;
}

void MainWindow::RefreshStatus() {
    if (_hwnd) InvalidateRect(_hwnd, nullptr, FALSE);
}

// ---------- 保存 ----------
void MainWindow::ScheduleSave() {
    _savePending = true;
    _saveDue = GetTickCount() + 120;
}

void MainWindow::SaveNow() {
    _savePending = false;
    SyncConfigFromRows();
    ConfigStore store;
    store.Save(*_cfg);
}

void MainWindow::SyncConfigFromRows() {
    if (!_cfg) return;
    _cfg->rules.clear();
    for (auto& r : _rows) _cfg->rules.push_back(r.rule);
    _cfg->masterOn          = _toggleMasterTarget;
    _cfg->minimizeToTaskbar = _toggleMinTarget;
    _cfg->runAtStartup      = _toggleStartTarget;
    _cfg->silentStart       = _toggleSilentTarget;
}

// ---------- 行增删 ----------
void MainWindow::AddRow() {
    RowUI ui;
    ui.uid = _nextUid++;
    // 新增的规则先不启用；等开始/结束时间都填好了再自动打开
    ui.rule.enabled = false;
    ui.rule.startMinute = -1;
    ui.rule.endMinute = -1;
    ui.rule.idleMinutes = 5;
    ui.toggleP = 0.f;
    ui.toggleTarget = false;
    ui.firstLayout = true;
    _rows.push_back(ui);

    SyncConfigFromRows();
    ScheduleSave();
    UpdateLayout();
    Reorder();
    _scrollT = std::max(0.f, (float)_rows.size() * (float)Theme::S(Theme::RowH) - (float)_listH);
    ClampScroll();
    if (_engine) { _engine->SetConfig(*_cfg); _engine->Tick(); }
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::DeleteRow(int i) {
    if (i < 0 || i >= (int)_rows.size()) return;
    if (_editRow == i) CancelEditIdle();
    _rows.erase(_rows.begin() + i);
    if (_editRow > i) --_editRow;
    SyncConfigFromRows();
    ScheduleSave();
    UpdateLayout();
    Reorder();
    ClampScroll();
    if (_engine) { _engine->SetConfig(*_cfg); _engine->Tick(); }
    InvalidateRect(_hwnd, nullptr, FALSE);
}

// ---------- 时间选择器 ----------
RECT MainWindow::PickerAnchor(int row, int which) const {
    RECT r = { 0, 0, 0, 0 };
    if (row < 0 || row >= (int)_rows.size()) return r;
    RECT rr = RowTimeRect(row, which);
    POINT tl = { rr.left, rr.top };
    POINT br = { rr.right, rr.bottom };
    ClientToScreen(_hwnd, &tl);
    ClientToScreen(_hwnd, &br);
    r.left = tl.x; r.top = tl.y; r.right = br.x; r.bottom = br.y;
    return r;
}

void MainWindow::OpenPicker(int row, int which) {
    if (row < 0 || row >= (int)_rows.size()) return;
    if (!_picker) {
        _picker = new TimePicker();
        _picker->Register(GetModuleHandleW(nullptr));
        _picker->Picked = [this](int col, int value) {
            if (_pickRow >= 0) OnPickerValue(_pickRow, _pickCol, col, value);
        };
    }

    _pickRow = row;
    _pickCol = which;

    const Rule& r = _rows[row].rule;
    int h = 0, m = 0;
    int v = (which == 0) ? r.startMinute : r.endMinute;
    if (v >= 0) { h = v / 60; m = v % 60; }

    RECT a = PickerAnchor(row, which);
    _picker->ShowAt(_hwnd, a.left, a.top, a.right, a.bottom, h, m, 0);
}

void MainWindow::OnPickerValue(int row, int field, int col, int value) {
    if (row < 0 || row >= (int)_rows.size()) return;
    RowUI& ui = _rows[row];

    // field: 0=开始时间 1=结束时间；col: 0=小时 1=分钟
    // 只改选中的那一段，另一段保持原样
    bool wasIncomplete = (ui.rule.startMinute < 0 || ui.rule.endMinute < 0);

    int& tgt = (field == 0) ? ui.rule.startMinute : ui.rule.endMinute;
    int cur = (tgt >= 0) ? tgt : 0;
    int h = cur / 60;
    int m = cur % 60;
    if (col == 0) h = value; else m = value;
    tgt = h * 60 + m;

    // 关屏规则：时间填齐就自动打开；亮度规则：不自动开，等用户手动开
    bool nowComplete = (ui.rule.startMinute >= 0 && ui.rule.endMinute >= 0);
    if (wasIncomplete && nowComplete && ui.rule.action == 0) {
        ui.rule.enabled = true;
        ui.toggleTarget = true;
    }

    SyncConfigFromRows();
    ScheduleSave();
    Reorder();
    if (_engine) { _engine->SetConfig(*_cfg); _engine->Tick(); }
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::ClosePicker() {
    if (_picker) _picker->Hide();
    _pickRow = -1;
    _pickCol = -1;
}

// ---------- 阈值键入 ----------
void MainWindow::BeginEditIdle(int row) {
    if (row < 0 || row >= (int)_rows.size()) return;
    _editRow = row;
    _editText = std::to_wstring(ClampIdle(_rows[row].rule.idleMinutes));
    _editFresh = true;
    SetFocus(_hwnd);
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::CommitEditIdle() {
    if (_editRow < 0) return;
    int row = _editRow;
    _editRow = -1;
    if (row >= 0 && row < (int)_rows.size() && !_editText.empty()) {
        _rows[row].rule.idleMinutes = ClampIdle(_wtoi(_editText.c_str()));
        SyncConfigFromRows();
        ScheduleSave();
        if (_engine) { _engine->SetConfig(*_cfg); _engine->Tick(); }
    }
    _editText.clear();
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::CancelEditIdle() {
    _editRow = -1;
    _editText.clear();
    InvalidateRect(_hwnd, nullptr, FALSE);
}

// ---------- v1.1：动作下拉 / 滑块 / 百分比 ----------

// 软件启动时读到的屏幕亮度，作为「调整亮度」的滑块初值
int MainWindow::DefaultBrightness() {
    static int cached = -1;
    if (cached > 0) return cached;
    CompositeBrightness b;
    int v = b.AnySupported() ? b.Get(-1) : 100;
    cached = (v > 0 ? v : 100);
    return cached;
}

void MainWindow::SetAction(int row, int action) {
    if (row < 0 || row >= (int)_rows.size()) return;
    RowUI& r = _rows[row];
    _menuRow = -1;

    if (r.rule.action == action) { InvalidateRect(_hwnd, nullptr, FALSE); return; }

    r.rule.action = (action == 1) ? 1 : 0;

    if (r.rule.action == 1) {
        if (r.rule.brightness < 0) r.rule.brightness = ClampBrightness(DefaultBrightness());
        r.sliderP = (float)(ClampBrightness(r.rule.brightness) - 1) / 99.f;
        // 亮度规则：改参数不自动开启规则开关（用户要求）
    } else {
        r.sliderP = 0.f;
    }

    RecalcOverlap();
    SyncConfigFromRows();
    ScheduleSave();
    if (_engine) { _engine->SetConfig(*_cfg); _engine->Tick(); }
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::BeginEditPct(int row) {
    if (row < 0 || row >= (int)_rows.size()) return;
    if (_editRow >= 0) CommitEditIdle();
    _briRow = row;
    _briText = std::to_wstring(ClampBrightness(_rows[row].rule.brightness));
    _briFresh = true;   // 首次按键替换原值
    SetFocus(_hwnd);
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::CommitEditPct() {
    if (_briRow < 0 || _briRow >= (int)_rows.size()) { _briRow = -1; _briText.clear(); return; }
    RowUI& r = _rows[_briRow];
    int v = _briText.empty() ? r.rule.brightness : _wtoi(_briText.c_str());
    if (v <= 0) v = r.rule.brightness;
    r.rule.brightness = ClampBrightness(v);
    r.sliderP = (float)(r.rule.brightness - 1) / 99.f;

    _briRow = -1;
    _briText.clear();
    SyncConfigFromRows();
    ScheduleSave();
    if (_engine) { _engine->SetConfig(*_cfg); _engine->Tick(); }
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::CancelEditPct() {
    _briRow = -1;
    _briText.clear();
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void MainWindow::SliderFromX(int row, int x) {
    if (row < 0 || row >= (int)_rows.size()) return;
    RECT sr = RowSliderRect(row);
    float w = (float)(sr.right - sr.left);
    if (w <= 0.f) return;
    float p = ((float)x - (float)sr.left) / w;
    if (p < 0.f) p = 0.f;
    if (p > 1.f) p = 1.f;
    _rows[row].sliderP = p;
    InvalidateRect(_hwnd, nullptr, FALSE);
}

// ---------- 托盘 ----------
// 设置窗口不再管理托盘：托盘由守护进程负责。
// 保留空实现只是为了不改动旧的调用点。
void MainWindow::NotifyShow() {}

