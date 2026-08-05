#include "hotkeydlg.h"
#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")

static const wchar_t* kDlgClass = L"FastShotHotkeyDlg";

#define IDC_HOTKEY 1001

namespace {

struct DlgState {
    UINT mods = 0;
    UINT vk   = 0;
    bool ok   = false;
    HWND hk   = nullptr;
    HFONT font = nullptr;
};

// HOTKEYF_* <-> MOD_* の変換
UINT HkFlagsToMod(BYTE f)
{
    UINT m = 0;
    if (f & HOTKEYF_SHIFT)   m |= MOD_SHIFT;
    if (f & HOTKEYF_CONTROL) m |= MOD_CONTROL;
    if (f & HOTKEYF_ALT)     m |= MOD_ALT;
    return m;
}

BYTE ModToHkFlags(UINT m)
{
    BYTE f = 0;
    if (m & MOD_SHIFT)   f |= HOTKEYF_SHIFT;
    if (m & MOD_CONTROL) f |= HOTKEYF_CONTROL;
    if (m & MOD_ALT)     f |= HOTKEYF_ALT;
    return f;
}

LRESULT CALLBACK DlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    DlgState* st = (DlgState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
    case WM_NCCREATE: {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        break;
    }

    case WM_CREATE: {
        st = (DlgState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
        HINSTANCE inst = ((CREATESTRUCTW*)lp)->hInstance;

        st->font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                               DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                               CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

        HWND label = CreateWindowExW(0, L"STATIC",
            L"Press the new shortcut key.\n"
            L"It must be combined with Ctrl, Alt or Shift.",
            WS_CHILD | WS_VISIBLE, 16, 14, 348, 40, hwnd, nullptr, inst, nullptr);

        st->hk = CreateWindowExW(WS_EX_CLIENTEDGE, HOTKEY_CLASSW, L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP, 16, 62, 348, 26,
            hwnd, (HMENU)(UINT_PTR)IDC_HOTKEY, inst, nullptr);

        HWND ok = CreateWindowExW(0, L"BUTTON", L"OK",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            176, 100, 90, 28, hwnd, (HMENU)(UINT_PTR)IDOK, inst, nullptr);

        HWND cancel = CreateWindowExW(0, L"BUTTON", L"Cancel",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            274, 100, 90, 28, hwnd, (HMENU)(UINT_PTR)IDCANCEL, inst, nullptr);

        for (HWND c : { label, st->hk, ok, cancel })
            if (c) SendMessageW(c, WM_SETFONT, (WPARAM)st->font, TRUE);

        // 修飾キー無し / Shift のみ は禁止し、その場合 Ctrl+Alt を補う
        SendMessageW(st->hk, HKM_SETRULES, (WPARAM)(HKCOMB_NONE | HKCOMB_S),
                     MAKELPARAM(HOTKEYF_CONTROL | HOTKEYF_ALT, 0));
        SendMessageW(st->hk, HKM_SETHOTKEY,
                     MAKEWORD((BYTE)st->vk, ModToHkFlags(st->mods)), 0);

        SetFocus(st->hk);
        return 0;
    }

    case WM_COMMAND:
        if (!st) break;
        switch (LOWORD(wp)) {
        case IDOK: {
            const LRESULT v = SendMessageW(st->hk, HKM_GETHOTKEY, 0, 0);
            const BYTE vk    = LOBYTE(LOWORD(v));
            const BYTE flags = HIBYTE(LOWORD(v));
            if (vk == 0) {
                MessageBoxW(hwnd, L"No shortcut key was entered.",
                            L"FastShot", MB_OK | MB_ICONWARNING);
                SetFocus(st->hk);
                return 0;
            }
            st->vk   = vk;
            st->mods = HkFlagsToMod(flags);
            if (st->mods == 0) {
                MessageBoxW(hwnd, L"Please combine the key with Ctrl, Alt or Shift.",
                            L"FastShot", MB_OK | MB_ICONWARNING);
                SetFocus(st->hk);
                return 0;
            }
            st->ok = true;
            DestroyWindow(hwnd);
            return 0;
        }
        case IDCANCEL:
            st->ok = false;
            DestroyWindow(hwnd);
            return 0;
        default:
            break;
        }
        break;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (st && st->font) { DeleteObject(st->font); st->font = nullptr; }
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

bool ShowHotkeyDialog(HINSTANCE inst, HWND owner, UINT& mods, UINT& vk)
{
    // ホットキーコントロールを使えるようにする
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_HOTKEY_CLASS | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc   = DlgProc;
        wc.hInstance     = inst;
        wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = kDlgClass;
        if (!RegisterClassExW(&wc)) return false;
        registered = true;
    }

    DlgState st;
    st.mods = mods;
    st.vk   = vk;

    const DWORD style   = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    const DWORD exStyle = WS_EX_DLGMODALFRAME;

    RECT r = { 0, 0, 380, 146 };
    AdjustWindowRectEx(&r, style, FALSE, exStyle);
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;

    // 呼び出し元のモニタ中央に出す
    POINT cur;
    GetCursorPos(&cur);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromPoint(cur, MONITOR_DEFAULTTOPRIMARY), &mi);
    const int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w) / 2;
    const int y = mi.rcWork.top  + ((mi.rcWork.bottom - mi.rcWork.top) - h) / 2;

    HWND dlg = CreateWindowExW(exStyle, kDlgClass, L"Change shortcut",
                               style, x, y, w, h, owner, nullptr, inst, &st);
    if (!dlg) return false;

    // 簡易モーダル
    if (owner) EnableWindow(owner, FALSE);
    ShowWindow(dlg, SW_SHOW);
    SetForegroundWindow(dlg);

    MSG msg;
    while (IsWindow(dlg)) {
        const BOOL got = GetMessageW(&msg, nullptr, 0, 0);
        if (got == 0) {                          // WM_QUIT
            PostQuitMessage((int)msg.wParam);    // 主ループへ渡し直す
            break;
        }
        if (got == -1) break;
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }

    if (st.ok) {
        mods = st.mods;
        vk   = st.vk;
    }
    return st.ok;
}
