#include "appicon.h"
#include "capture.h"

HICON MakeAppIcon(int size)
{
    if (size <= 0) size = 32;

    // まずは exe に埋め込んだアイコンリソースを使う。
    // マルチサイズなので、どの表示倍率でも鮮明になる。
    HICON res = (HICON)LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP_ICON),
                                  IMAGE_ICON, size, size, LR_DEFAULTCOLOR);
    if (res) return res;

    // リソースが無いビルドでも動くよう、ピクセルから描く実装を残しておく
    Dib d;
    if (!CreateDib32(size, size, d)) return nullptr;

    BYTE* px = (BYTE*)d.bits;
    memset(px, 0, (size_t)size * size * 4);

    const double s      = size / 32.0;
    const double margin = 2.0 * s;
    const double radius = 6.0 * s;
    const double x0 = margin, y0 = margin;
    const double x1 = size - margin, y1 = size - margin;

    auto put = [&](int x, int y, BYTE r, BYTE g, BYTE b) {
        if (x < 0 || y < 0 || x >= size || y >= size) return;
        BYTE* p = px + ((size_t)y * size + x) * 4;
        p[0] = b; p[1] = g; p[2] = r; p[3] = 255;   // BGRA
    };

    auto inRounded = [&](double x, double y) {
        if (x < x0 || x > x1 || y < y0 || y > y1) return false;
        const double cx = std::clamp(x, x0 + radius, x1 - radius);
        const double cy = std::clamp(y, y0 + radius, y1 - radius);
        const double dx = x - cx, dy = y - cy;
        return dx * dx + dy * dy <= radius * radius + 0.5;
    };

    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            if (inRounded(x + 0.5, y + 0.5)) put(x, y, 0, 120, 215);

    // 白いクロップマーク（四隅のカギ括弧）
    const int a = (int)(9 * s), b = (int)(23 * s);
    const int len = std::max(2, (int)(5 * s));
    const int th  = std::max(1, (int)(2 * s));
    for (int t = 0; t < th; ++t) {
        for (int i = 0; i < len; ++i) {
            put(a + i, a + t, 255, 255, 255);
            put(a + t, a + i, 255, 255, 255);
            put(b - i, a + t, 255, 255, 255);
            put(b - t, a + i, 255, 255, 255);
            put(a + i, b - t, 255, 255, 255);
            put(a + t, b - i, 255, 255, 255);
            put(b - i, b - t, 255, 255, 255);
            put(b - t, b - i, 255, 255, 255);
        }
    }

    std::vector<BYTE> maskBits(((size_t)((size + 31) / 32) * 4) * size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, maskBits.data());

    ICONINFO ii = {};
    ii.fIcon    = TRUE;
    ii.hbmMask  = mask;
    ii.hbmColor = d.bmp;
    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(mask);
    d.Reset();
    return icon;
}

UINT GetDpiForPoint(POINT pt)
{
    // Win8.1 以降なら shcore.dll の GetDpiForMonitor でモニタ単位の DPI が取れる
    typedef HRESULT (WINAPI *GetDpiForMonitorFn)(HMONITOR, int, UINT*, UINT*);
    static GetDpiForMonitorFn fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE m = LoadLibraryW(L"shcore.dll");   // プロセス終了まで保持する
        if (m) fn = (GetDpiForMonitorFn)GetProcAddress(m, "GetDpiForMonitor");
    }
    if (fn) {
        HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
        UINT dx = 96, dy = 96;
        if (SUCCEEDED(fn(mon, 0 /* MDT_EFFECTIVE_DPI */, &dx, &dy)) && dx) return dx;
    }
    HDC dc = GetDC(nullptr);
    UINT d = dc ? (UINT)GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(nullptr, dc);
    return d ? d : 96;
}

HCURSOR MakeCrosshairCursor(int size)
{
    if (size < 16) size = 32;

    Dib d;
    if (!CreateDib32(size, size, d)) return nullptr;

    BYTE* px = (BYTE*)d.bits;
    memset(px, 0, (size_t)size * size * 4);

    auto put = [&](int x, int y, BYTE v) {
        if (x < 0 || y < 0 || x >= size || y >= size) return;
        BYTE* p = px + ((size_t)y * size + x) * 4;
        p[0] = v; p[1] = v; p[2] = v; p[3] = 255;
    };

    const int c    = size / 2;                       // 中心（ホットスポット）
    const int t    = (size <= 40) ? 1 : (size <= 72 ? 3 : 5);   // 白線の太さ（奇数）
    const int half = t / 2;
    const int gap  = std::max(3, size / 8);          // 中心の抜き（狙いを定めやすくする）
    const int len  = size / 2 - 2;                   // 腕の長さ

    // 軸に沿った距離 a、軸からの距離 b で腕の内外を判定する
    auto onArm = [](int a, int b, int hf, int gp, int ln) {
        return std::abs(b) <= hf && std::abs(a) > gp && std::abs(a) <= ln;
    };

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const int dx = x - c, dy = y - c;

            const bool core = onArm(dx, dy, half,     gap,     len)
                           || onArm(dy, dx, half,     gap,     len);
            const bool edge = onArm(dx, dy, half + 1, gap - 1, len + 1)
                           || onArm(dy, dx, half + 1, gap - 1, len + 1);

            if (core)      put(x, y, 255);   // 白い芯
            else if (edge) put(x, y, 0);     // 黒い縁取り（明るい背景でも見える）
        }
    }

    std::vector<BYTE> maskBits(((size_t)((size + 31) / 32) * 4) * size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, maskBits.data());

    ICONINFO ii = {};
    ii.fIcon    = FALSE;          // カーソルとして作る
    ii.xHotspot = (DWORD)c;
    ii.yHotspot = (DWORD)c;
    ii.hbmMask  = mask;
    ii.hbmColor = d.bmp;
    HCURSOR cur = (HCURSOR)CreateIconIndirect(&ii);

    DeleteObject(mask);
    d.Reset();
    return cur;
}

void SetWindowAppIcons(HWND hwnd, HICON* outSmall, HICON* outBig)
{
    if (outSmall) *outSmall = nullptr;
    if (outBig)   *outBig   = nullptr;
    if (!hwnd) return;

    // 小: タイトルバーとタスクバー、大: Alt+Tab
    HICON small = MakeAppIcon(GetSystemMetrics(SM_CXSMICON));
    HICON big   = MakeAppIcon(GetSystemMetrics(SM_CXICON));

    if (small) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)small);
    if (big)   SendMessageW(hwnd, WM_SETICON, ICON_BIG,   (LPARAM)big);

    // 呼び出し側が破棄できるように返す。編集ウィンドウは何度も作られるため、
    // 受け取らないと 1 枚ずつアイコンが積み上がる。
    if (outSmall) *outSmall = small;
    if (outBig)   *outBig   = big;
}
