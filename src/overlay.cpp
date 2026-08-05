#include "overlay.h"
#include "appicon.h"

static const wchar_t* kOverlayClass = L"FastShotOverlay";

// システムの十字カーソルは拡大されてぼやけるため、
// カーソルのあるモニタの DPI に合わせて実寸で作り直す。
void Overlay::UpdateCrosshair()
{
    POINT pt;
    GetCursorPos(&pt);
    const UINT dpi = GetDpiForPoint(pt);

    int size = MulDiv(32, (int)dpi, 96);
    size = std::max(size, GetSystemMetrics(SM_CXCURSOR));   // 大きいカーソル設定も尊重する
    size = std::clamp(size, 24, 128);
    if (size == crossSize_ && curCross_) return;

    HCURSOR fresh = MakeCrosshairCursor(size);
    if (!fresh) {
        // 自前生成に失敗してもカーソルが消えないようにする
        if (!curCross_) curCross_ = LoadCursor(nullptr, IDC_CROSS);
        return;
    }

    if (curCross_ && crossSize_ > 0) DestroyCursor(curCross_);   // 既定カーソルは破棄しない
    curCross_  = fresh;
    crossSize_ = size;
}

// ---------------------------------------------------------------- 生成・破棄

bool Overlay::Create(HINSTANCE inst, Config* cfg)
{
    inst_ = inst;
    cfg_  = cfg;

    UpdateCrosshair();

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc   = WndProcThunk;
    wc.hInstance     = inst;
    wc.hCursor       = nullptr;   // WM_SETCURSOR で自前のものを出す
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kOverlayClass;
    wc.style         = CS_DBLCLKS;
    if (!RegisterClassExW(&wc)) return false;

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kOverlayClass, L"FastShot",
        WS_POPUP,
        0, 0, 100, 100,
        nullptr, nullptr, inst, this);
    if (!hwnd_) return false;

    uiFont_ = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    return true;
}

void Overlay::Destroy()
{
    Hide(false);
    cap_.Reset();
    if (uiFont_)   { DeleteObject(uiFont_);   uiFont_ = nullptr; }
    if (curCross_ && crossSize_ > 0) DestroyCursor(curCross_);
    curCross_ = nullptr;
    if (hwnd_)     { DestroyWindow(hwnd_);    hwnd_ = nullptr; }
}

LRESULT CALLBACK Overlay::WndProcThunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Overlay* self = nullptr;
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        self = (Overlay*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
        self->hwnd_ = hwnd;
    } else {
        self = (Overlay*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (self) return self->WndProc(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------- 表示・非表示

void Overlay::PrepareDCs()
{
    ReleaseDCs();

    HDC screen = GetDC(nullptr);

    shotDC_  = CreateCompatibleDC(screen);
    shotOld_ = SelectObject(shotDC_, cap_.shot.bmp);

    dimDC_  = CreateCompatibleDC(screen);
    dimOld_ = SelectObject(dimDC_, cap_.dimmed.bmp);

    backDC_  = CreateCompatibleDC(screen);
    backBmp_ = CreateCompatibleBitmap(screen, cap_.w, cap_.h);
    backOld_ = SelectObject(backDC_, backBmp_);

    ReleaseDC(nullptr, screen);
}

void Overlay::ReleaseDCs()
{
    if (shotDC_)  { SelectObject(shotDC_, shotOld_); DeleteDC(shotDC_); shotDC_ = nullptr; }
    if (dimDC_)   { SelectObject(dimDC_,  dimOld_);  DeleteDC(dimDC_);  dimDC_  = nullptr; }
    if (backDC_)  { SelectObject(backDC_, backOld_); DeleteDC(backDC_); backDC_ = nullptr; }
    if (backBmp_) { DeleteObject(backBmp_); backBmp_ = nullptr; }
}

void Overlay::Begin(Mode mode)
{
    if (visible_) return;
    if (!CaptureScreen(cap_)) return;

    hasSel_ = false;
    phase_  = Phase::Select;
    mode_   = mode;      // 呼び出しごとに決める。前回の選択は引き継がない。
    path_.clear();
    SetRectEmpty(&sel_);

    UpdateCrosshair();   // モニタが変わっていれば作り直す
    PrepareDCs();

    SetWindowPos(hwnd_, HWND_TOPMOST,
                 cap_.originX, cap_.originY, cap_.w, cap_.h,
                 SWP_SHOWWINDOW | SWP_NOACTIVATE);
    visible_ = true;

    SetForegroundWindow(hwnd_);
    SetActiveWindow(hwnd_);
    SetFocus(hwnd_);

    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);
    SetCursor(curCross_ ? curCross_ : LoadCursor(nullptr, IDC_CROSS));
}

void Overlay::Hide(bool notifyCancel)
{
    if (GetCapture() == hwnd_) ReleaseCapture();

    // ShowWindow が WM_KILLFOCUS を発生させるので先にフラグを倒して再入を防ぐ
    const bool wasVisible = visible_;
    visible_ = false;
    if (wasVisible) ShowWindow(hwnd_, SW_HIDE);

    phase_  = Phase::Select;
    hasSel_ = false;
    path_.clear();
    ReleaseDCs();   // cap_ のビットマップは次回のために残す

    if (wasVisible && notifyCancel && onCancelled) onCancelled();
}

// ---------------------------------------------------------------- 描画

void Overlay::OnPaint()
{
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd_, &ps);
    if (backDC_) {
        SaveDC(backDC_);
        IntersectClipRect(backDC_, ps.rcPaint.left, ps.rcPaint.top,
                          ps.rcPaint.right, ps.rcPaint.bottom);
        Render(backDC_, ps.rcPaint);
        RestoreDC(backDC_, -1);

        BitBlt(hdc, ps.rcPaint.left, ps.rcPaint.top,
               ps.rcPaint.right - ps.rcPaint.left,
               ps.rcPaint.bottom - ps.rcPaint.top,
               backDC_, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
    }
    EndPaint(hwnd_, &ps);
}

void Overlay::Render(HDC dc, const RECT& clip)
{
    if (!dimDC_ || !shotDC_) return;

    const int cw = clip.right - clip.left;
    const int ch = clip.bottom - clip.top;

    // 減光した画面全体
    BitBlt(dc, clip.left, clip.top, cw, ch, dimDC_, clip.left, clip.top, SRCCOPY);

    if (mode_ == Mode::Free) {
        // なぞっている線だけを描く。囲んだ中を明るくすると
        // 線を伸ばすたびに画面全体を描き直すことになり、追従が鈍るため。
        if (path_.empty()) DrawHint(dc);
        else               DrawFreePath(dc);
        return;
    }

    if (!hasSel_) {
        DrawHint(dc);
        return;
    }

    // 選択範囲だけ元の明るさに戻す
    RECT hit;
    if (IntersectRect(&hit, &sel_, &clip)) {
        BitBlt(dc, hit.left, hit.top, hit.right - hit.left, hit.bottom - hit.top,
               shotDC_, hit.left, hit.top, SRCCOPY);
    }

    DrawSelectionFrame(dc);
    DrawSizeLabel(dc);
}

void Overlay::DrawHint(HDC dc)
{
    POINT cur;
    GetCursorPos(&cur);
    MONITORINFO mi = { sizeof(mi) };
    if (!GetMonitorInfoW(MonitorFromPoint(cur, MONITOR_DEFAULTTOPRIMARY), &mi)) return;

    RECT r = {
        mi.rcMonitor.left   - cap_.originX,
        mi.rcMonitor.top    - cap_.originY,
        mi.rcMonitor.right  - cap_.originX,
        mi.rcMonitor.bottom - cap_.originY,
    };

    const wchar_t* msg = (mode_ == Mode::Free)
        ? L"Freehand - draw around what you want      Tab: rectangle      Esc: cancel"
        : L"Rectangle - drag to select an area      Tab: freehand      Esc: cancel";

    HFONT old = (HFONT)SelectObject(dc, uiFont_);
    SetBkMode(dc, TRANSPARENT);

    RECT calc = { 0, 0, 0, 0 };
    DrawTextW(dc, msg, -1, &calc, DT_CALCRECT | DT_SINGLELINE);

    const int boxW = (calc.right - calc.left) + 40;
    const int boxH = (calc.bottom - calc.top) + 22;
    RECT box;
    box.left   = (r.left + r.right) / 2 - boxW / 2;
    box.top    = (r.top + r.bottom) / 2 - boxH / 2;
    box.right  = box.left + boxW;
    box.bottom = box.top + boxH;

    HBRUSH br = CreateSolidBrush(kBarBack);
    HPEN   pn = CreatePen(PS_SOLID, 1, RGB(80, 80, 88));
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pn);
    RoundRect(dc, box.left, box.top, box.right, box.bottom, 10, 10);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pn);

    SetTextColor(dc, kBarText);
    DrawTextW(dc, msg, -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
}

void Overlay::DrawSelectionFrame(HDC dc)
{
    HPEN pen = CreatePen(PS_SOLID, 2, kAccent);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, sel_.left - 1, sel_.top - 1, sel_.right + 1, sel_.bottom + 1);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pen);
}

// なぞった軌跡。離した時点で始点と終点が結ばれる。
void Overlay::DrawFreePath(HDC dc)
{
    if (path_.size() < 2) {
        if (path_.empty()) return;
        // 点をひとつ打っただけの状態
        HBRUSH br = CreateSolidBrush(kAccent);
        RECT d = { path_[0].x - 2, path_[0].y - 2, path_[0].x + 2, path_[0].y + 2 };
        FillRect(dc, &d, br);
        DeleteObject(br);
        return;
    }

    LOGBRUSH lb = { BS_SOLID, kAccent, 0 };
    HPEN pen = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                            2, &lb, 0, nullptr);
    HGDIOBJ op = SelectObject(dc, pen);
    Polyline(dc, path_.data(), (int)path_.size());
    SelectObject(dc, op);
    DeleteObject(pen);

    // 始点を示す丸。ここへ戻ってくれば閉じる。
    HBRUSH br = CreateSolidBrush(kAccent);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op2 = SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, path_[0].x - 4, path_[0].y - 4, path_[0].x + 5, path_[0].y + 5);
    SelectObject(dc, op2);
    SelectObject(dc, ob);
    DeleteObject(br);
}

void Overlay::DrawSizeLabel(HDC dc)
{
    wchar_t buf[64];
    wsprintfW(buf, L"%d × %d", sel_.right - sel_.left, sel_.bottom - sel_.top);

    HFONT old = (HFONT)SelectObject(dc, uiFont_);
    SetBkMode(dc, TRANSPARENT);

    RECT calc = { 0, 0, 0, 0 };
    DrawTextW(dc, buf, -1, &calc, DT_CALCRECT | DT_SINGLELINE);

    const int w = (calc.right - calc.left) + 16;
    const int h = (calc.bottom - calc.top) + 8;

    RECT box;
    box.left = sel_.left;
    box.top  = sel_.top - h - 6;
    if (box.top < 0) box.top = sel_.top + 6;
    box.right  = box.left + w;
    box.bottom = box.top + h;

    HBRUSH br = CreateSolidBrush(kBarBack);
    FillRect(dc, &box, br);
    DeleteObject(br);

    SetTextColor(dc, kBarText);
    DrawTextW(dc, buf, -1, &box, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, old);
}

// ---------------------------------------------------------------- 確定

void Overlay::Commit()
{
    if (!hasSel_ || !shotDC_) { Hide(true); return; }

    const int w = sel_.right - sel_.left;
    const int h = sel_.bottom - sel_.top;
    if (w < 1 || h < 1) { Hide(true); return; }

    Dib out;
    if (!CreateDib32(w, h, out)) { Hide(true); return; }

    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = SelectObject(dc, out.bmp);
    BitBlt(dc, 0, 0, w, h, shotDC_, sel_.left, sel_.top, SRCCOPY);
    GdiFlush();
    SelectObject(dc, old);
    DeleteDC(dc);

    HBITMAP result = out.bmp;
    out.bmp = nullptr;   // 所有権は onSelected 側へ

    Hide(false);         // 先にオーバーレイを畳んでから編集ウィンドウを出す

    if (onSelected) onSelected(result, w, h);
    else DeleteObject(result);
}

RECT Overlay::PathBounds() const
{
    RECT r = { 0, 0, 0, 0 };
    if (path_.empty()) return r;

    r.left = r.right = path_[0].x;
    r.top = r.bottom = path_[0].y;
    for (const POINT& p : path_) {
        r.left   = std::min(r.left,   p.x);
        r.top    = std::min(r.top,    p.y);
        r.right  = std::max(r.right,  p.x);
        r.bottom = std::max(r.bottom, p.y);
    }
    r.right  += 1;   // 端の 1px を含める
    r.bottom += 1;
    r.left   = std::max(0L, r.left);
    r.top    = std::max(0L, r.top);
    r.right  = std::min((LONG)cap_.w, r.right);
    r.bottom = std::min((LONG)cap_.h, r.bottom);
    return r;
}

// 囲まれた内側だけを切り出す。外側は画像の余白と同じ白で埋める。
void Overlay::CommitFree()
{
    if (path_.size() < 3 || !shotDC_) { Hide(true); return; }

    const RECT bb = PathBounds();
    const int w = bb.right - bb.left;
    const int h = bb.bottom - bb.top;
    if (w < 4 || h < 4) { Hide(true); return; }

    Dib out;
    if (!CreateDib32(w, h, out)) { Hide(true); return; }

    HRGN rgn = CreatePolygonRgn(path_.data(), (int)path_.size(), WINDING);
    if (!rgn) { Hide(true); return; }
    OffsetRgn(rgn, -bb.left, -bb.top);

    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = SelectObject(dc, out.bmp);

    RECT all = { 0, 0, w, h };
    HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &all, white);
    DeleteObject(white);

    SelectClipRgn(dc, rgn);
    BitBlt(dc, 0, 0, w, h, shotDC_, bb.left, bb.top, SRCCOPY);
    SelectClipRgn(dc, nullptr);
    GdiFlush();

    SelectObject(dc, old);
    DeleteDC(dc);
    DeleteObject(rgn);

    HBITMAP result = out.bmp;
    out.bmp = nullptr;   // 所有権は onSelected 側へ

    Hide(false);
    if (onSelected) onSelected(result, w, h);
    else DeleteObject(result);
}

void Overlay::InvalidateSel(const RECT& oldSel, const RECT& newSel)
{
    RECT r;
    UnionRect(&r, &oldSel, &newSel);
    InflateRect(&r, 90, 90);
    InvalidateRect(hwnd_, &r, FALSE);
}

// ---------------------------------------------------------------- メッセージ処理

LRESULT Overlay::WndProc(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        OnPaint();
        return 0;

    case WM_SETCURSOR:
        SetCursor(curCross_ ? curCross_ : LoadCursor(nullptr, IDC_CROSS));
        return TRUE;

    case WM_KILLFOCUS:
        if (visible_) Hide(true);
        return 0;

    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (mode_ == Mode::Free) {
            path_.clear();
            path_.push_back(pt);
            phase_ = Phase::Dragging;
            SetCapture(hwnd_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        anchor_ = pt;
        sel_    = { pt.x, pt.y, pt.x, pt.y };
        hasSel_ = true;
        phase_  = Phase::Dragging;
        SetCapture(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }

    case WM_MOUSEMOVE: {
        if (phase_ != Phase::Dragging) return 0;
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };

        if (mode_ == Mode::Free) {
            if (path_.empty()) return 0;
            const POINT last = path_.back();
            if (pt.x == last.x && pt.y == last.y) return 0;
            pt.x = std::clamp(pt.x, 0L, (LONG)cap_.w);
            pt.y = std::clamp(pt.y, 0L, (LONG)cap_.h);
            path_.push_back(pt);
            // 増えた線の周りだけ描き直す
            RECT r = { std::min(last.x, pt.x), std::min(last.y, pt.y),
                       std::max(last.x, pt.x), std::max(last.y, pt.y) };
            InflateRect(&r, 6, 6);
            InvalidateRect(hwnd_, &r, FALSE);
            return 0;
        }

        RECT old = sel_;
        sel_.left   = std::max(0L, std::min(anchor_.x, pt.x));
        sel_.top    = std::max(0L, std::min(anchor_.y, pt.y));
        sel_.right  = std::min((LONG)cap_.w, std::max(anchor_.x, pt.x));
        sel_.bottom = std::min((LONG)cap_.h, std::max(anchor_.y, pt.y));
        InvalidateSel(old, sel_);
        return 0;
    }

    case WM_LBUTTONUP: {
        if (phase_ != Phase::Dragging) return 0;
        if (GetCapture() == hwnd_) ReleaseCapture();

        if (mode_ == Mode::Free) {
            const RECT bb = PathBounds();
            if (path_.size() < 3 || bb.right - bb.left < 4 || bb.bottom - bb.top < 4) {
                path_.clear();          // 小さすぎる囲みはやり直し
                phase_ = Phase::Select;
                InvalidateRect(hwnd_, nullptr, FALSE);
                return 0;
            }
            CommitFree();
            return 0;
        }

        if (sel_.right - sel_.left < 4 || sel_.bottom - sel_.top < 4) {
            // 小さすぎる選択はやり直し
            hasSel_ = false;
            phase_  = Phase::Select;
            SetRectEmpty(&sel_);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        Commit();   // 離した時点で確定し、編集ウィンドウへ渡す
        return 0;
    }

    case WM_RBUTTONDOWN:
        Hide(true);
        return 0;

    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { Hide(true); return 0; }
        if (wp == VK_RETURN && hasSel_ && mode_ == Mode::Rect) { Commit(); return 0; }

        // 選択のしかたを切り替える（描いている最中は受け付けない）
        if (phase_ == Phase::Dragging) return 0;
        if (wp == VK_TAB || wp == 'F' || wp == 'R') {
            const Mode want = (wp == 'F') ? Mode::Free
                            : (wp == 'R') ? Mode::Rect
                            : (mode_ == Mode::Rect ? Mode::Free : Mode::Rect);
            if (want != mode_) {
                mode_   = want;
                hasSel_ = false;
                path_.clear();
                SetRectEmpty(&sel_);
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
