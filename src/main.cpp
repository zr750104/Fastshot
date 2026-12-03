// FastShot - Windows 用 高速起動スクリーンショットツール
//
// タスクトレイに常駐し、グローバルホットキーで即座に範囲選択オーバーレイを出す。
// 範囲を決めるとオーバーレイは閉じ、通常のウィンドウとして編集画面が開くので、
// 編集中でも他のアプリを普通に操作できる。

#include "common.h"
#include "config.h"
#include "capture.h"
#include "imageio.h"
#include "appicon.h"
#include "overlay.h"
#include "editor.h"
#include "hotkeydlg.h"
#include "update.h"

#include <shobjidl.h>
#include <shlwapi.h>
#include <memory>

// 編集ウィンドウが閉じられたときの後片付け用（wParam = HWND）
#define WM_APP_EDITOR_GONE  (WM_APP + 20)
// 更新チェックのワーカースレッドからの通知（wParam: 手動チェックなら 1）
#define WM_APP_UPDATE_DONE  (WM_APP + 21)

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "shlwapi.lib")

// トレイメニューのコマンドID
enum {
    IDM_CAPTURE = 1,
    IDM_CAPTURE_FREE,
    IDM_CAPTURE_3S,      // 3 秒後に撮る
    IDM_CAPTURE_5S,      // 5 秒後に撮る
    IDM_OPENDIR,
    IDM_CHOOSEDIR,
    IDM_HOTKEY,
    IDM_AUTOSAVE,
    IDM_AUTOCOPY,
    IDM_LIVECOPY,
    IDM_AUTOSTART,
    IDM_OPENCONFIG,
    IDM_UPDATE,
    IDM_EXIT,
};

static const wchar_t* kMainClass = L"FastShotMain";
static const wchar_t* kMutexName = L"FastShot_SingleInstance_Mutex";
static const wchar_t* kRunKey    = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* kRunValue  = L"FastShot";

static HINSTANCE       g_inst = nullptr;
static HWND            g_hwnd = nullptr;
static Config          g_cfg;
static Overlay         g_overlay;
static const UINT_PTR  TIMER_DELAYED_CAPTURE = 1;   // 遅延キャプチャの待ち時間
static NOTIFYICONDATAW g_nid = {};
static UINT            g_taskbarCreated = 0;

// 編集ウィンドウは複数同時に開ける
static std::vector<std::unique_ptr<Editor>> g_editors;
static Editor* g_recaptureFrom = nullptr;   // New ボタンで一時的に隠した編集ウィンドウ
static bool    g_shuttingDown  = false;

// 更新チェックの結果（ワーカースレッドが書き、完了通知後に主スレッドが読む）
static UpdateInfo   g_update;
static std::wstring g_updateError;
static volatile LONG g_updateBusy = 0;

// ---------------------------------------------------------------- トレイ

static void UpdateTrayTip()
{
    std::wstring tip = L"FastShot - press " + HotkeyToString(g_cfg.hotkeyMods, g_cfg.hotkeyVk) + L" to capture";
    lstrcpynW(g_nid.szTip, tip.c_str(), (int)(sizeof(g_nid.szTip) / sizeof(wchar_t)));
    g_nid.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
}

static void AddTrayIcon()
{
    g_nid = {};
    g_nid.cbSize           = sizeof(g_nid);
    g_nid.hWnd             = g_hwnd;
    g_nid.uID              = 1;
    g_nid.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon            = MakeAppIcon(GetSystemMetrics(SM_CXSMICON));

    std::wstring tip = L"FastShot - press " + HotkeyToString(g_cfg.hotkeyMods, g_cfg.hotkeyVk) + L" to capture";
    lstrcpynW(g_nid.szTip, tip.c_str(), (int)(sizeof(g_nid.szTip) / sizeof(wchar_t)));

    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

static void RemoveTrayIcon()
{
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    if (g_nid.hIcon) { DestroyIcon(g_nid.hIcon); g_nid.hIcon = nullptr; }
}

static void Notify(const wchar_t* title, const wchar_t* text)
{
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = NIIF_NONE;
    lstrcpynW(n.szInfoTitle, title, (int)(sizeof(n.szInfoTitle) / sizeof(wchar_t)));
    lstrcpynW(n.szInfo,      text,  (int)(sizeof(n.szInfo)      / sizeof(wchar_t)));
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

// ---------------------------------------------------------------- 自動起動

static bool IsAutoStart()
{
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
        return false;
    LONG r = RegQueryValueExW(key, kRunValue, nullptr, nullptr, nullptr, nullptr);
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}

static void SetAutoStart(bool on)
{
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (on) {
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring cmd = L"\"" + std::wstring(exe) + L"\"";
        RegSetValueExW(key, kRunValue, 0, REG_SZ,
                       (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kRunValue);
    }
    RegCloseKey(key);
}

// ---------------------------------------------------------------- ホットキー

static bool RegisterCaptureHotkey()
{
    UnregisterHotKey(g_hwnd, HOTKEY_CAPTURE);
    return RegisterHotKey(g_hwnd, HOTKEY_CAPTURE,
                          g_cfg.hotkeyMods | MOD_NOREPEAT, g_cfg.hotkeyVk) != FALSE;
}

static void ChangeHotkey()
{
    UINT mods = g_cfg.hotkeyMods;
    UINT vk   = g_cfg.hotkeyVk;
    if (!ShowHotkeyDialog(g_inst, g_hwnd, mods, vk)) return;

    const UINT oldMods = g_cfg.hotkeyMods;
    const UINT oldVk   = g_cfg.hotkeyVk;

    g_cfg.hotkeyMods = mods;
    g_cfg.hotkeyVk   = vk;

    if (RegisterCaptureHotkey()) {
        SaveConfig(g_cfg);
        UpdateTrayTip();
        Notify(L"Shortcut changed",
               HotkeyToString(g_cfg.hotkeyMods, g_cfg.hotkeyVk).c_str());
        return;
    }

    // 取れなかったので元に戻す
    g_cfg.hotkeyMods = oldMods;
    g_cfg.hotkeyVk   = oldVk;
    RegisterCaptureHotkey();

    std::wstring msg = HotkeyToString(mods, vk) +
        L" could not be registered - another application is using it.\n"
        L"Reverted to " + HotkeyToString(oldMods, oldVk) + L".";
    MessageBoxW(g_hwnd, msg.c_str(), L"FastShot", MB_OK | MB_ICONWARNING);
}

// ---------------------------------------------------------------- 保存先の選択

static std::wstring ShortenPath(const std::wstring& path, int chars)
{
    if ((int)path.size() <= chars) return path;
    std::vector<wchar_t> buf(chars + 8, 0);
    if (PathCompactPathExW(buf.data(), path.c_str(), chars, 0)) return buf.data();
    return path;
}

static bool IsWritableDir(const std::wstring& dir)
{
    wchar_t probe[MAX_PATH] = {};
    if (!GetTempFileNameW(dir.c_str(), L"fs_", 0, probe)) return false;
    DeleteFileW(probe);
    return true;
}

static bool ChooseSaveDir(std::wstring& dir)
{
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
        return false;

    bool ok = false;
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts)))
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);

    dlg->SetTitle(L"Choose the folder for screenshots");
    dlg->SetOkButtonLabel(L"Save here");

    if (!g_cfg.saveDir.empty()) {
        EnsureDirectory(g_cfg.saveDir);
        IShellItem* cur = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(g_cfg.saveDir.c_str(), nullptr, IID_PPV_ARGS(&cur))) && cur) {
            dlg->SetFolder(cur);
            cur->Release();
        }
    }

    if (SUCCEEDED(dlg->Show(g_hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                dir = path;
                ok = true;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return ok;
}

static void ApplySaveDir(const std::wstring& dir)
{
    if (dir.empty()) return;

    if (!EnsureDirectory(dir) || !IsWritableDir(dir)) {
        std::wstring msg = L"Cannot save to this folder.\n\n" + dir +
                           L"\n\nPlease choose a folder you have write access to.";
        MessageBoxW(g_hwnd, msg.c_str(), L"FastShot", MB_OK | MB_ICONWARNING);
        return;
    }

    g_cfg.saveDir = dir;
    SaveConfig(g_cfg);
    Notify(L"Save folder changed", g_cfg.saveDir.c_str());
}

// ---------------------------------------------------------------- 更新

// URL は主スレッドで写し取って渡す（g_cfg を別スレッドから触らないため）
struct UpdateReq { bool manual; std::wstring url; };

static DWORD WINAPI UpdateThread(LPVOID param)
{
    UpdateReq* req = (UpdateReq*)param;
    const bool manual = req->manual;
    const std::wstring url = req->url;
    delete req;

    g_updateError.clear();
    if (!UpdateCheck(url, g_update, g_updateError)) {
        g_update = UpdateInfo{};
    }
    PostMessageW(g_hwnd, WM_APP_UPDATE_DONE, manual ? 1 : 0, 0);
    return 0;
}

// 通信を伴うので必ず別スレッドで行う（起動やUIを止めないため）
static void StartUpdateCheck(bool manual)
{
    if (g_cfg.updateUrl.empty()) {
        if (manual) {
            MessageBoxW(g_hwnd,
                L"No update source is configured.\n\n"
                L"Set [update] url in config.ini to an https:// address\n"
                L"or a shared folder path, then restart FastShot.",
                L"FastShot", MB_OK | MB_ICONINFORMATION);
        }
        return;
    }
    if (InterlockedCompareExchange(&g_updateBusy, 1, 0) != 0) return;   // 二重実行を防ぐ

    UpdateReq* req = new UpdateReq{ manual, g_cfg.updateUrl };
    HANDLE th = CreateThread(nullptr, 0, UpdateThread, req, 0, nullptr);
    if (th) CloseHandle(th);
    else { delete req; InterlockedExchange(&g_updateBusy, 0); }
}

static void OnUpdateCheckDone(bool manual)
{
    InterlockedExchange(&g_updateBusy, 0);

    if (!g_update.newer) {
        if (manual) {
            std::wstring msg = g_updateError.empty()
                ? L"FastShot " FASTSHOT_VERSION L" is up to date."
                : L"Could not check for updates:\n" + g_updateError;
            MessageBoxW(g_hwnd, msg.c_str(), L"FastShot",
                        MB_OK | (g_updateError.empty() ? MB_ICONINFORMATION : MB_ICONWARNING));
        }
        return;
    }

    std::wstring msg = L"FastShot " + g_update.version + L" is available.\n"
                       L"You are running " FASTSHOT_VERSION L".\n\n";
    if (!g_update.notes.empty()) msg += g_update.notes + L"\n\n";
    msg += L"Download and restart now?";

    if (MessageBoxW(g_hwnd, msg.c_str(), L"FastShot update",
                    MB_YESNO | MB_ICONQUESTION) != IDYES) return;

    std::wstring err;
    if (UpdateApplyAndRestart(g_update, err)) {
        DestroyWindow(g_hwnd);   // 新しい版が起動済み。こちらは終了する。
        return;
    }
    MessageBoxW(g_hwnd, (L"Update failed:\n" + err).c_str(),
                L"FastShot", MB_OK | MB_ICONERROR);
}

// ---------------------------------------------------------------- トレイメニュー

static void ShowTrayMenu()
{
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    // バージョンを先頭に出す（クリック不可の見出し）
    AppendMenuW(menu, MF_STRING | MF_DISABLED | MF_GRAYED, 0,
                L"FastShot  " FASTSHOT_VERSION);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    std::wstring cap = L"New capture (rectangle)\t" + HotkeyToString(g_cfg.hotkeyMods, g_cfg.hotkeyVk);
    AppendMenuW(menu, MF_STRING, IDM_CAPTURE,      cap.c_str());
    AppendMenuW(menu, MF_STRING, IDM_CAPTURE_FREE, L"New capture (freehand)");
    AppendMenuW(menu, MF_STRING, IDM_CAPTURE_3S,   L"Capture in 3 seconds");
    AppendMenuW(menu, MF_STRING, IDM_CAPTURE_5S,   L"Capture in 5 seconds");
    AppendMenuW(menu, MF_STRING, IDM_HOTKEY,  L"Change shortcut...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    std::wstring cur = g_cfg.saveDir.empty() ? L"(not set)" : ShortenPath(g_cfg.saveDir, 48);
    AppendMenuW(menu, MF_STRING | MF_DISABLED | MF_GRAYED, 0, (L"Save to: " + cur).c_str());
    AppendMenuW(menu, MF_STRING, IDM_OPENDIR,   L"    Open folder");
    AppendMenuW(menu, MF_STRING, IDM_CHOOSEDIR, L"    Change folder...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    AppendMenuW(menu, MF_STRING | (g_cfg.autoSave ? MF_CHECKED : 0), IDM_AUTOSAVE,  L"Auto-save PNG");
    AppendMenuW(menu, MF_STRING | (g_cfg.liveCopy ? MF_CHECKED : 0), IDM_LIVECOPY,  L"Copy on every edit");
    AppendMenuW(menu, MF_STRING | (g_cfg.autoCopy ? MF_CHECKED : 0), IDM_AUTOCOPY,  L"Copy to clipboard when finished");
    AppendMenuW(menu, MF_STRING | (IsAutoStart()  ? MF_CHECKED : 0), IDM_AUTOSTART, L"Run at Windows startup");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_OPENCONFIG, L"Open config file");
    AppendMenuW(menu, MF_STRING, IDM_UPDATE,     L"Check for updates...");
    AppendMenuW(menu, MF_STRING, IDM_EXIT,       L"Exit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, g_hwnd, nullptr);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

// ---------------------------------------------------------------- キャプチャの流れ

// from が指定された場合、そのウィンドウが写り込まないよう隠してから撮る
static void StartCapture(Editor* from, Overlay::Mode mode = Overlay::Mode::Rect)
{
    g_recaptureFrom = nullptr;
    if (g_overlay.Visible()) return;   // 既に選択中なら何もしない

    if (from && from->Visible()) {
        from->Hide();
        g_recaptureFrom = from;
        // 隠れたウィンドウの下が描き直されるのを待つ
        Sleep(140);
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    g_overlay.Begin(mode);

    // 何らかの理由で選択画面が出なかった場合、隠した編集ウィンドウを戻す
    if (!g_overlay.Visible() && g_recaptureFrom) {
        g_recaptureFrom->Reshow();
        g_recaptureFrom = nullptr;
    }
}

static void StartCapture() { StartCapture(nullptr); }   // ホットキーはいつも四角

static void OnSelected(HBITMAP bmp, int w, int h)
{
    g_recaptureFrom = nullptr;

    // キャプチャごとに新しい編集ウィンドウを開く
    auto ed = std::make_unique<Editor>();
    if (!ed->Create(g_inst, &g_cfg)) {
        DeleteObject(bmp);
        return;
    }
    ed->onNewCapture = [](Editor* self) { StartCapture(self); };
    ed->onAutoSaved  = [](const std::wstring& path) { Notify(L"Saved", path.c_str()); };
    ed->onClosed     = [](Editor* self) {
        // ウィンドウプロシージャの中なので、後始末はメッセージにして遅らせる
        if (!g_shuttingDown) PostMessageW(g_hwnd, WM_APP_EDITOR_GONE, (WPARAM)self, 0);
    };

    Editor* raw = ed.get();
    g_editors.push_back(std::move(ed));
    raw->Open(bmp, w, h);   // 保存とクリップボードは Editor 側で行う
}

static void OnCancelled()
{
    if (g_recaptureFrom) {
        g_recaptureFrom->Reshow();
        g_recaptureFrom = nullptr;
    }
}

// ---------------------------------------------------------------- ウィンドウ

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == g_taskbarCreated && g_taskbarCreated != 0) {
        AddTrayIcon();
        return 0;
    }

    switch (msg) {
    case WM_TIMER:
        if (wp == TIMER_DELAYED_CAPTURE) {
            KillTimer(g_hwnd, TIMER_DELAYED_CAPTURE);
            StartCapture();
        }
        return 0;

    case WM_HOTKEY:
        if (wp == HOTKEY_CAPTURE) StartCapture();
        return 0;

    case WM_APP_UPDATE_DONE:
        OnUpdateCheckDone(wp != 0);
        return 0;

    case WM_APP_EDITOR_GONE: {
        // 閉じられた編集ウィンドウのインスタンスを解放する
        Editor* gone = (Editor*)wp;
        if (g_recaptureFrom == gone) g_recaptureFrom = nullptr;
        for (auto it = g_editors.begin(); it != g_editors.end(); ++it) {
            if (it->get() == gone) { g_editors.erase(it); break; }
        }
        return 0;
    }

    case WM_TRAYICON:
        switch (LOWORD(lp)) {
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
            StartCapture();
            break;
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            ShowTrayMenu();
            break;
        default:
            break;
        }
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDM_CAPTURE:
            StartCapture();
            break;
        case IDM_CAPTURE_3S:
        case IDM_CAPTURE_5S: {
            // 少し待ってから撮る。その間に右クリックメニューなどを開いておける。
            // 画面は選択画面を出す前に撮るので、開いたメニューもそのまま写る。
            const bool five = (LOWORD(wp) == IDM_CAPTURE_5S);
            // 通知は出さない（数秒残るので、撮った画像に写り込んでしまう）
            SetTimer(g_hwnd, TIMER_DELAYED_CAPTURE, five ? 5000 : 3000, nullptr);
            break;
        }
        case IDM_CAPTURE_FREE:
            StartCapture(nullptr, Overlay::Mode::Free);
            break;
        case IDM_HOTKEY:
            ChangeHotkey();
            break;
        case IDM_OPENDIR:
            if (!g_cfg.saveDir.empty() && EnsureDirectory(g_cfg.saveDir))
                ShellExecuteW(nullptr, L"open", g_cfg.saveDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            else
                MessageBoxW(hwnd, L"The save folder is not set, or it could not be created.\n"
                                  L"Please pick one from \"Change folder...\".",
                            L"FastShot", MB_OK | MB_ICONWARNING);
            break;
        case IDM_CHOOSEDIR: {
            std::wstring dir;
            if (ChooseSaveDir(dir)) ApplySaveDir(dir);
            break;
        }
        case IDM_AUTOSAVE:
            g_cfg.autoSave = !g_cfg.autoSave;
            SaveConfig(g_cfg);
            break;
        case IDM_AUTOCOPY:
            g_cfg.autoCopy = !g_cfg.autoCopy;
            SaveConfig(g_cfg);
            break;
        case IDM_LIVECOPY:
            g_cfg.liveCopy = !g_cfg.liveCopy;
            SaveConfig(g_cfg);
            break;
        case IDM_AUTOSTART:
            SetAutoStart(!IsAutoStart());
            break;
        case IDM_OPENCONFIG: {
            std::wstring ini = GetConfigPath();
            if (!ini.empty())
                ShellExecuteW(nullptr, L"open", L"notepad.exe", ini.c_str(), nullptr, SW_SHOWNORMAL);
            break;
        }
        case IDM_UPDATE:
            StartUpdateCheck(true);
            break;
        case IDM_EXIT:
            DestroyWindow(hwnd);
            break;
        default:
            break;
        }
        return 0;

    case WM_DESTROY:
        RemoveTrayIcon();
        UnregisterHotKey(hwnd, HOTKEY_CAPTURE);
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------- エントリポイント

static void EnableDpiAwareness()
{
    using SetCtxFn = BOOL (WINAPI*)(HANDLE);
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    auto setCtx = user32 ? (SetCtxFn)GetProcAddress(user32, "SetProcessDpiAwarenessContext") : nullptr;
    if (setCtx && setCtx((HANDLE)-4)) return;   // PER_MONITOR_AWARE_V2
    SetProcessDPIAware();
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int)
{
    g_inst = inst;

    // 更新直後の再起動では、旧プロセスが終了するまで少し待つ
    const bool relaunched = UpdateIsRelaunch();
    HANDLE mutex = nullptr;
    for (int attempt = 0; ; ++attempt) {
        mutex = CreateMutexW(nullptr, TRUE, kMutexName);
        if (mutex && GetLastError() != ERROR_ALREADY_EXISTS) break;
        if (mutex) { CloseHandle(mutex); mutex = nullptr; }
        if (!relaunched || attempt >= 40) {          // 約12秒まで待つ
            MessageBoxW(nullptr, L"FastShot is already running.\nLook for its icon in the notification area.",
                        L"FastShot", MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        Sleep(300);
    }

    UpdateCleanupOld();   // 前回の更新で残った古い exe を掃除する

    EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    LoadConfig(g_cfg);
    SaveConfig(g_cfg);   // 旧版の ini に新しい項目を補って書き戻す

    WNDCLASSEXW wc = { sizeof(wc) };
    wc.lpfnWndProc   = MainWndProc;
    wc.hInstance     = inst;
    wc.lpszClassName = kMainClass;
    RegisterClassExW(&wc);

    g_hwnd = CreateWindowExW(0, kMainClass, L"FastShot", WS_OVERLAPPED,
                             0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) return 1;

    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    if (!g_overlay.Create(inst, &g_cfg)) {
        MessageBoxW(nullptr, L"Failed to initialise the window.", L"FastShot", MB_OK | MB_ICONERROR);
        return 1;
    }

    g_overlay.onSelected  = OnSelected;
    g_overlay.onCancelled = OnCancelled;

    if (!RegisterCaptureHotkey()) {
        std::wstring msg =
            L"Could not register the shortcut " + HotkeyToString(g_cfg.hotkeyMods, g_cfg.hotkeyVk) +
            L".\n"
            L"Another application may already be using it.\n\n"
            L"Pick a different key from \"Change shortcut...\" in the tray menu.\n"
            L"Capturing from the tray icon still works.";
        MessageBoxW(nullptr, msg.c_str(), L"FastShot", MB_OK | MB_ICONWARNING);
    }

    AddTrayIcon();

    if (relaunched) {
        Notify(L"FastShot updated", L"Now running version " FASTSHOT_VERSION);
    } else if (g_cfg.checkOnStartup) {
        StartUpdateCheck(false);   // 起動時に 1 回だけ確認する
    }

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    g_shuttingDown = true;
    g_editors.clear();      // 各 Editor のデストラクタでウィンドウも閉じる
    g_overlay.Destroy();
    CoUninitialize();
    if (mutex) { ReleaseMutex(mutex); CloseHandle(mutex); }
    return (int)msg.wParam;
}
