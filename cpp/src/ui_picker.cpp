#include "ui_picker.h"
#include "theme.h"
#include <windowsx.h>
#include <cmath>
#include <string>

using namespace Gdiplus;

namespace {
const wchar_t* kPickClass = L"ScreenAutoOff.Picker";
const int kItemH = 28;      // 逻辑像素
const int kPadX = 6;
const int kPadY = 6;
const int kColW = 56;
const int kColGap = 6;
const int kRows = 6;        // 可视高度 = 6 项 = 168 + padding
const int kTimerId = 2;

int Sc(int v) { return Theme::S((float)v); }

void LocalRoundPath(GraphicsPath& p, const RectF& r, float radius) {
    float d = radius * 2.f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    if (d <= 0.f) {
        p.AddRectangle(r);
        return;
    }
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
    p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
    p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
    p.CloseFigure();
}
}

TimePicker::TimePicker() {
    _scale = Theme::g_scale;
    Layout();
}

TimePicker::~TimePicker() {
    if (_hwnd) DestroyWindow(_hwnd);
}

void TimePicker::Layout() {
    _width = Sc(kPadX * 2 + kColW * 2 + kColGap);
    _height = Sc(kPadY * 2 + kItemH * kRows);
}

void TimePicker::Register(HINSTANCE hinst) {
    WNDCLASSEXW wc = { sizeof(wc) };
    wc.style = CS_DROPSHADOW;
    wc.lpfnWndProc = WndProcStatic;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kPickClass;
    RegisterClassExW(&wc);
}

LRESULT CALLBACK TimePicker::WndProcStatic(HWND h, UINT m, WPARAM w, LPARAM l) {
    TimePicker* self = nullptr;
    if (m == WM_NCCREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)l;
        self = (TimePicker*)cs->lpCreateParams;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)self);
        self->_hwnd = h;
    } else {
        self = (TimePicker*)GetWindowLongPtrW(h, GWLP_USERDATA);
    }
    if (!self) return DefWindowProcW(h, m, w, l);
    return self->WndProc(m, w, l);
}

void TimePicker::ShowAt(HWND owner, int al, int at, int ar, int ab, int hour, int minute, int column) {
    _owner = owner;
    _hour = hour < 0 ? 0 : hour;
    _minute = minute < 0 ? 0 : minute;
    _activeCol = column;
    _typed.clear();
    _typedFresh = true;

    CenterOn(0, _hour);
    CenterOn(1, _minute);
    _off[0] = _tgt[0];
    _off[1] = _tgt[1];

    // 位置：默认在锚点下方 6px，越界则翻到上方
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);

    int x = al - Sc(kPadX);
    int y = ab + Sc(6);
    if (y + _height > wa.bottom - Sc(8)) y = at - _height - Sc(6);
    if (y < wa.top + Sc(8)) y = wa.top + Sc(8);
    if (x + _width > wa.right - Sc(8)) x = wa.right - Sc(8) - _width;
    if (x < wa.left + Sc(8)) x = wa.left + Sc(8);

    if (!_hwnd) {
        _hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kPickClass, L"",
                                WS_POPUP, x, y, _width, _height,
                                owner, nullptr, GetModuleHandleW(nullptr), this);
        if (!_hwnd) return;
    } else {
        SetWindowPos(_hwnd, HWND_TOPMOST, x, y, _width, _height, SWP_SHOWWINDOW);
    }

    ShowWindow(_hwnd, SW_SHOWNOACTIVATE);
    InvalidateRect(_hwnd, nullptr, FALSE);
    SetTimer(_hwnd, kTimerId, 16, nullptr);
    SetFocus(_hwnd);
}

void TimePicker::Hide() {
    if (!_hwnd) return;
    KillTimer(_hwnd, kTimerId);
    ShowWindow(_hwnd, SW_HIDE);
}

void TimePicker::CenterOn(int col, int value) {
    int max = (col == 0) ? 23 : 59;
    if (value < 0) value = 0;
    if (value > max) value = max;
    _tgt[col] = (float)value;
    _off[col] = (float)value;
    _vel[col] = 0.f;
}

void TimePicker::RaisePick(int col) {
    int max = (col == 0) ? 23 : 59;
    int v = (int)lround(_off[col]);
    if (v < 0) v = 0;
    if (v > max) v = max;
    _off[col] = (float)v;
    _tgt[col] = (float)v;
    if (col == 0) _hour = v; else _minute = v;
    if (Picked) Picked(col, v);
}

void TimePicker::StartAnim() {
    if (_hwnd) SetTimer(_hwnd, kTimerId, 16, nullptr);
}

LRESULT TimePicker::WndProc(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(_hwnd, &ps);
        Draw(hdc);
        EndPaint(_hwnd, &ps);
        return 0;
    }

    case WM_TIMER: {
        if (wp != kTimerId) break;
        ULONGLONG now = GetTickCount64();
        float dt = _lastFrame ? (float)(now - _lastFrame) / 1000.f : 0.016f;
        _lastFrame = now;
        if (dt <= 0.f || dt > 0.25f) dt = 0.016f;

        bool dirty = false;
        for (int c = 0; c < 2; ++c) {
            if (fabsf(_off[c] - _tgt[c]) > 0.004f) {
                _off[c] = Theme::Approach(_off[c], _tgt[c], dt, Theme::DurFade);
                dirty = true;
            } else if (_off[c] != _tgt[c]) {
                _off[c] = _tgt[c];
                dirty = true;
            }
        }
        if (!dirty) KillTimer(_hwnd, kTimerId);
        if (dirty) InvalidateRect(_hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(_hwnd, &pt);
        int col = (pt.x < _width / 2) ? 0 : 1;
        int max = (col == 0) ? 23 : 59;
        int delta = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;

        _activeCol = col;
        float v = _tgt[col] + delta;
        if (v < 0.f) v = 0.f;
        if (v > (float)max) v = (float)max;
        _tgt[col] = v;
        if (col == 0) _hour = (int)v; else _minute = (int)v;
        StartAnim();
        if (Picked) Picked(col, (int)v);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int col = (pt.x < _width / 2) ? 0 : 1;
        _activeCol = col;
        _dragCol = col;
        _dragStartY = (float)pt.y;
        _dragStartOff = _off[col];
        _dragStartRow = (int)lround(_off[col]);
        _moved = false;
        SetCapture(_hwnd);
        SetFocus(_hwnd);
        return 0;
    }

    case WM_MOUSEMOVE: {
        if (_dragCol < 0) return 0;
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float dy = _dragStartY - (float)pt.y;
        if (fabsf(dy) > Sc(3)) _moved = true;
        if (!_moved) return 0;

        int max = (_dragCol == 0) ? 23 : 59;
        float v = _dragStartOff + dy / (float)Sc(kItemH);
        if (v < 0.f) v = 0.f;
        if (v > (float)max) v = (float)max;
        _off[_dragCol] = v;
        _tgt[_dragCol] = v;
        InvalidateRect(_hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_LBUTTONUP: {
        if (_dragCol < 0) return 0;
        int col = _dragCol;
        _dragCol = -1;
        ReleaseCapture();

        if (_moved) {
            _tgt[col] = (float)lround(_off[col]);
            StartAnim();
            RaisePick(col);
        } else {
            // 点选：算出点中的行
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            float centerY = (float)_height / 2.f;
            float rel = ((float)pt.y - centerY) / (float)Sc(kItemH);
            int max = (col == 0) ? 23 : 59;
            int v = (int)lround(_off[col] + rel);
            if (v < 0) v = 0;
            if (v > max) v = max;
            _tgt[col] = (float)v;
            StartAnim();
            RaisePick(col);
        }
        return 0;
    }

    case WM_CHAR: {
        wchar_t ch = (wchar_t)wp;
        if (ch >= L'0' && ch <= L'9') {
            if (_typedFresh) { _typed.clear(); _typedFresh = false; }
            if (_typed.size() < 2) _typed.push_back(ch);
            InvalidateRect(_hwnd, nullptr, FALSE);
            // 满两位立即提交
            if (_typed.size() >= 2) CommitTyped();
            return 0;
        }
        if (ch == VK_BACK) {
            if (!_typed.empty()) _typed.pop_back();
            InvalidateRect(_hwnd, nullptr, FALSE);
            return 0;
        }
        if (ch == VK_RETURN) { CommitTyped(); Hide(); return 0; }
        if (ch == VK_ESCAPE) { Hide(); return 0; }
        return 0;
    }

    case WM_KEYDOWN: {
        int max = (_activeCol == 0) ? 23 : 59;
        if (wp == VK_UP || wp == VK_DOWN) {
            float v = _tgt[_activeCol] + (wp == VK_UP ? -1.f : 1.f);
            if (v < 0.f) v = 0.f;
            if (v > (float)max) v = (float)max;
            _tgt[_activeCol] = v;
            StartAnim();
            if (_activeCol == 0) _hour = (int)v; else _minute = (int)v;
            if (Picked) Picked(_activeCol, (int)v);
            return 0;
        }
        if (wp == VK_TAB) {
            _activeCol = 1 - _activeCol;
            _typed.clear();
            _typedFresh = true;
            InvalidateRect(_hwnd, nullptr, FALSE);
            return 0;
        }
        if (wp == VK_ESCAPE) { Hide(); return 0; }
        if (wp == VK_RETURN) { CommitTyped(); Hide(); return 0; }
        return 0;
    }

    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) Hide();
        return 0;

    case WM_MOUSEACTIVATE:
        return MA_ACTIVATE;
    }
    return DefWindowProcW(_hwnd, msg, wp, lp);
}

void TimePicker::CommitTyped() {
    if (_typed.empty()) return;
    int v = _wtoi(_typed.c_str());
    int max = (_activeCol == 0) ? 23 : 59;
    if (v < 0) v = 0;
    if (v > max) v = max;
    _typed.clear();
    _typedFresh = true;

    _tgt[_activeCol] = (float)v;
    StartAnim();
    if (_activeCol == 0) _hour = v; else _minute = v;
    if (Picked) Picked(_activeCol, v);

    _activeCol = 1 - _activeCol;   // 自动切到下一列
    InvalidateRect(_hwnd, nullptr, FALSE);
}

void TimePicker::Draw(HDC hdc) {
    // 双缓冲
    HDC mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, _width, _height);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);

    {
        Graphics g(mem);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);

        // 底
        SolidBrush bg(Color(255, 255, 255, 255));
        g.FillRectangle(&bg, 0, 0, _width, _height);

        DrawColumn(g, 0, (float)Sc(kPadX));
        DrawColumn(g, 1, (float)Sc(kPadX + kColW + kColGap));

        // 边框
        Pen pen(Color(255, 0xEC, 0xEC, 0xEC), 1.f);
        GraphicsPath path;
        LocalRoundPath(path, RectF(0.5f, 0.5f, (float)_width - 1.f, (float)_height - 1.f), (float)Sc(8));
        g.DrawPath(&pen, &path);
    }

    BitBlt(hdc, 0, 0, _width, _height, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}

void TimePicker::DrawColumn(Graphics& g, int col, float x) {
    int max = (col == 0) ? 23 : 59;
    float itemH = (float)Sc(kItemH);
    float colW = (float)Sc(kColW);
    float centerY = (float)_height / 2.f;
    float off = _off[col];

    FontFamily fam(FONT_EN);
    Font font(&fam, (float)Sc(13), FontStyleRegular, UnitPixel);

    int baseIdx = (int)floorf(off);
    for (int k = -4; k <= 4; ++k) {
        int idx = baseIdx + k;
        if (idx < 0 || idx > max) continue;

        float y = centerY + ((float)idx - off) * itemH;
        if (y < -itemH || y > (float)_height + itemH) continue;

        wchar_t buf[8];
        swprintf(buf, 8, L"%02d", idx);

        float dist = fabsf((float)idx - off);
        // 选中项：黑底白字圆角
        if (dist < 0.5f) {
            float a = 1.f - dist * 2.f;
            if (a < 0.f) a = 0.f;
            BYTE alpha = (BYTE)(255 * a);
            SolidBrush black(Color(alpha, 0x11, 0x11, 0x11));
            GraphicsPath p;
            LocalRoundPath(p, RectF(x, y - itemH / 2.f + 1.f, colW, itemH - 2.f), (float)Sc(5));
            g.FillPath(&black, &p);
            SolidBrush white(Color(255, 255, 255, 255));
            StringFormat fmt;
            fmt.SetAlignment(StringAlignmentCenter);
            fmt.SetLineAlignment(StringAlignmentCenter);
            g.DrawString(buf, -1, &font, RectF(x, y - itemH / 2.f, colW, itemH), &fmt, &white);
        } else {
            int alpha = (int)(200 - (dist - 0.5f) * 46);
            if (alpha < 55) alpha = 55;
            if (alpha > 200) alpha = 200;
            SolidBrush brush(Color((BYTE)alpha, 0x11, 0x11, 0x11));
            StringFormat fmt;
            fmt.SetAlignment(StringAlignmentCenter);
            fmt.SetLineAlignment(StringAlignmentCenter);
            g.DrawString(buf, -1, &font, RectF(x, y - itemH / 2.f, colW, itemH), &fmt, &brush);
        }
    }

    // 键入数字时在活动列上方显示
    if (_activeCol == col && !_typed.empty()) {
        FontFamily fam2(FONT_CN);
        Font f2(&fam2, (float)Sc(10), FontStyleRegular, UnitPixel);
        SolidBrush b2(Color(255, 0xD9, 0x30, 0x25));
        StringFormat fmt;
        fmt.SetAlignment(StringAlignmentCenter);
        g.DrawString(_typed.c_str(), -1, &f2, RectF(x, 2.f, colW, (float)Sc(14)), &fmt, &b2);
    }
}
