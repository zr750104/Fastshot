#include "capture.h"

void Dib::Reset()
{
    if (bmp) DeleteObject(bmp);
    bmp = nullptr;
    bits = nullptr;
    w = h = 0;
}

void Capture::Reset()
{
    shot.Reset();
    dimmed.Reset();
    originX = originY = 0;
    w = h = 0;
}

bool CreateDib32(int w, int h, Dib& out)
{
    out.Reset();
    if (w <= 0 || h <= 0) return false;

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = w;
    bi.bmiHeader.biHeight      = -h;           // 負値 = トップダウン
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);

    if (!bmp) return false;

    out.bmp  = bmp;
    out.bits = bits;
    out.w    = w;
    out.h    = h;
    return true;
}

// 減光用の 1x1 黒ビットマップ（使い回す）
static HBITMAP GetBlackDot()
{
    static HBITMAP black = nullptr;
    if (!black) {
        Dib d;
        if (CreateDib32(1, 1, d)) {
            *(DWORD*)d.bits = 0x00000000; // 黒
            black = d.bmp;                // 意図的に解放しない（プロセス終了まで保持）
        }
    }
    return black;
}

bool CaptureScreen(Capture& cap)
{
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0) return false;

    // 解像度が変わっていなければバッファを作り直さない
    if (cap.w != vw || cap.h != vh || !cap.shot.Valid() || !cap.dimmed.Valid()) {
        if (!CreateDib32(vw, vh, cap.shot))   { cap.Reset(); return false; }
        if (!CreateDib32(vw, vh, cap.dimmed)) { cap.Reset(); return false; }
        cap.w = vw;
        cap.h = vh;
    }
    cap.originX = vx;
    cap.originY = vy;

    HDC screen = GetDC(nullptr);
    HDC mem    = CreateCompatibleDC(screen);
    if (!screen || !mem) {
        if (mem) DeleteDC(mem);
        if (screen) ReleaseDC(nullptr, screen);
        return false;
    }

    // 1) 元画像を取り込む（CAPTUREBLT でレイヤードウィンドウも含める）
    HGDIOBJ old = SelectObject(mem, cap.shot.bmp);
    BitBlt(mem, 0, 0, vw, vh, screen, vx, vy, SRCCOPY | CAPTUREBLT);

    // 2) 減光版を作る（元画像をコピーして黒を半透明で重ねる）
    SelectObject(mem, cap.dimmed.bmp);
    BitBlt(mem, 0, 0, vw, vh, screen, vx, vy, SRCCOPY | CAPTUREBLT);

    HBITMAP black = GetBlackDot();
    if (black) {
        HDC dotDC = CreateCompatibleDC(screen);
        HGDIOBJ oldDot = SelectObject(dotDC, black);
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, kDimAlpha, 0 };
        AlphaBlend(mem, 0, 0, vw, vh, dotDC, 0, 0, 1, 1, bf);
        SelectObject(dotDC, oldDot);
        DeleteDC(dotDC);
    }

    SelectObject(mem, old);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return true;
}
