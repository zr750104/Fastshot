#include "config.h"
#include <cwchar>
#include <shlobj.h>

// 既知フォルダのパスを取得するヘルパ
static std::wstring KnownFolder(REFKNOWNFOLDERID id)
{
    PWSTR raw = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw)) && raw) {
        result = raw;
    }
    if (raw) CoTaskMemFree(raw);
    return result;
}

std::wstring GetAppDataDir()
{
    std::wstring dir = KnownFolder(FOLDERID_RoamingAppData);
    if (dir.empty()) return L"";
    dir += L"\\FastShot";
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring GetConfigPath()
{
    std::wstring dir = GetAppDataDir();
    if (dir.empty()) return L"";
    return dir + L"\\config.ini";
}

static std::wstring DefaultSaveDir()
{
    std::wstring pics = KnownFolder(FOLDERID_Pictures);
    if (pics.empty()) return L"";
    return pics + L"\\Screenshots";
}

void LoadConfig(Config& cfg)
{
    cfg.saveDir = DefaultSaveDir();

    const std::wstring ini = GetConfigPath();
    if (ini.empty() || GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // 初回起動時は既定値をそのまま書き出しておく（ユーザーが編集しやすいように）
        SaveConfig(cfg);
        return;
    }

    cfg.hotkeyMods = GetPrivateProfileIntW(L"hotkey", L"mods", (int)cfg.hotkeyMods, ini.c_str());
    cfg.hotkeyVk   = GetPrivateProfileIntW(L"hotkey", L"vk",   (int)cfg.hotkeyVk,   ini.c_str());

    wchar_t buf[MAX_PATH] = {};
    GetPrivateProfileStringW(L"save", L"dir", cfg.saveDir.c_str(), buf, MAX_PATH, ini.c_str());
    if (buf[0]) cfg.saveDir = buf;

    cfg.autoSave = GetPrivateProfileIntW(L"save", L"autoSave", cfg.autoSave ? 1 : 0, ini.c_str()) != 0;
    cfg.autoCopy = GetPrivateProfileIntW(L"save", L"autoCopy", cfg.autoCopy ? 1 : 0, ini.c_str()) != 0;
    cfg.liveCopy = GetPrivateProfileIntW(L"save", L"liveCopy", cfg.liveCopy ? 1 : 0, ini.c_str()) != 0;

    wchar_t up[1024] = {};
    GetPrivateProfileStringW(L"update", L"url", L"", up, 1024, ini.c_str());
    // 空欄（未設定、または以前の版が書き出した設定ファイル）なら組み込みの既定に戻す。
    // 更新を止めたいときは checkOnStartup=0 を使う。
    cfg.updateUrl = up[0] ? up : kDefaultUpdateUrl;
    cfg.checkOnStartup =
        GetPrivateProfileIntW(L"update", L"checkOnStartup", cfg.checkOnStartup ? 1 : 0, ini.c_str()) != 0;

    int r = GetPrivateProfileIntW(L"pen", L"r", GetRValue(cfg.penColor), ini.c_str());
    int g = GetPrivateProfileIntW(L"pen", L"g", GetGValue(cfg.penColor), ini.c_str());
    int b = GetPrivateProfileIntW(L"pen", L"b", GetBValue(cfg.penColor), ini.c_str());
    cfg.penColor = RGB(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255));

    cfg.penWidth = std::clamp((int)GetPrivateProfileIntW(L"pen", L"width", cfg.penWidth, ini.c_str()), 1, 32);
    cfg.textSize = std::clamp((int)GetPrivateProfileIntW(L"pen", L"textSize", cfg.textSize, ini.c_str()), 8, 96);
    {
        wchar_t pc[32] = {};
        GetPrivateProfileStringW(L"pen", L"pressureCurve", L"", pc, 32, ini.c_str());
        const double v = pc[0] ? _wtof(pc) : cfg.pressureCurve;
        cfg.pressureCurve = (v > 0.0) ? std::clamp(v, 0.3, 3.0) : 1.0;   // 極端な値は丸める
    }
}

static void WriteInt(const wchar_t* sec, const wchar_t* key, int v, const std::wstring& ini)
{
    wchar_t buf[32];
    wsprintfW(buf, L"%d", v);
    WritePrivateProfileStringW(sec, key, buf, ini.c_str());
}

void SaveConfig(const Config& cfg)
{
    const std::wstring ini = GetConfigPath();
    if (ini.empty()) return;

    WriteInt(L"hotkey", L"mods", (int)cfg.hotkeyMods, ini);
    WriteInt(L"hotkey", L"vk",   (int)cfg.hotkeyVk,   ini);

    WritePrivateProfileStringW(L"save", L"dir", cfg.saveDir.c_str(), ini.c_str());
    WriteInt(L"save", L"autoSave", cfg.autoSave ? 1 : 0, ini);
    WriteInt(L"save", L"autoCopy", cfg.autoCopy ? 1 : 0, ini);
    WriteInt(L"save", L"liveCopy", cfg.liveCopy ? 1 : 0, ini);

    WritePrivateProfileStringW(L"update", L"url", cfg.updateUrl.c_str(), ini.c_str());
    WriteInt(L"update", L"checkOnStartup", cfg.checkOnStartup ? 1 : 0, ini);

    WriteInt(L"pen", L"r", GetRValue(cfg.penColor), ini);
    WriteInt(L"pen", L"g", GetGValue(cfg.penColor), ini);
    WriteInt(L"pen", L"b", GetBValue(cfg.penColor), ini);
    WriteInt(L"pen", L"width", cfg.penWidth, ini);
    WriteInt(L"pen", L"textSize", cfg.textSize, ini);
    {
        wchar_t pc[32];
        swprintf(pc, 32, L"%.2f", cfg.pressureCurve);
        WritePrivateProfileStringW(L"pen", L"pressureCurve", pc, ini.c_str());
    }
}

std::wstring HotkeyToString(UINT mods, UINT vk)
{
    std::wstring s;
    if (mods & MOD_CONTROL) s += L"Ctrl+";
    if (mods & MOD_ALT)     s += L"Alt+";
    if (mods & MOD_SHIFT)   s += L"Shift+";
    if (mods & MOD_WIN)     s += L"Win+";

    // 仮想キーコードから表示名を得る
    UINT sc = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    switch (vk) {
    case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END:
    case VK_PRIOR:  case VK_NEXT:   case VK_LEFT: case VK_RIGHT:
    case VK_UP:     case VK_DOWN:   case VK_SNAPSHOT:
        sc |= 0x100; // 拡張キー
        break;
    default: break;
    }
    wchar_t name[64] = {};
    if (GetKeyNameTextW((LONG)(sc << 16), name, 64) > 0) {
        s += name;
    } else {
        s += (wchar_t)vk;
    }
    return s;
}
