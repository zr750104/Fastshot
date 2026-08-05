#include "update.h"
#include <wininet.h>

#pragma comment(lib, "wininet.lib")

// ---------------------------------------------------------------- 補助

static std::wstring ExePath()
{
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return buf;
}

static std::wstring TempFilePath(const wchar_t* prefix)
{
    wchar_t dir[MAX_PATH] = {};
    if (!GetTempPathW(MAX_PATH, dir)) return L"";
    wchar_t path[MAX_PATH] = {};
    if (!GetTempFileNameW(dir, prefix, 0, path)) return L"";
    return path;
}

// http(s) 以外はファイルパス（UNC 含む）として扱う
static bool IsHttpUrl(const std::wstring& s)
{
    return _wcsnicmp(s.c_str(), L"http://", 7) == 0
        || _wcsnicmp(s.c_str(), L"https://", 8) == 0;
}

// "1.2.3" -> {1,2,3}
static void ParseVersion(const std::wstring& s, int out[3])
{
    out[0] = out[1] = out[2] = 0;
    int idx = 0, val = 0;
    bool any = false;
    for (wchar_t c : s) {
        if (c >= L'0' && c <= L'9') { val = val * 10 + (c - L'0'); any = true; }
        else if (c == L'.') {
            if (idx < 3) out[idx] = val;
            ++idx; val = 0; any = false;
            if (idx >= 3) break;
        } else {
            break;   // 数字とドット以外が来たら打ち切る
        }
    }
    if (any && idx < 3) out[idx] = val;
}

static bool IsNewer(const std::wstring& candidate, const std::wstring& current)
{
    int a[3], b[3];
    ParseVersion(candidate, a);
    ParseVersion(current, b);
    for (int i = 0; i < 3; ++i) {
        if (a[i] > b[i]) return true;
        if (a[i] < b[i]) return false;
    }
    return false;
}

// ---------------------------------------------------------------- 取得

static bool HttpDownload(const std::wstring& url, const std::wstring& dest, std::wstring& error)
{
    // INTERNET_OPEN_TYPE_PRECONFIG により、社内プロキシの設定がそのまま使われる
    HINTERNET net = InternetOpenW(L"FastShot", INTERNET_OPEN_TYPE_PRECONFIG,
                                  nullptr, nullptr, 0);
    if (!net) { error = L"InternetOpen failed"; return false; }

    const DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE
                      | INTERNET_FLAG_PRAGMA_NOCACHE | INTERNET_FLAG_KEEP_CONNECTION;
    HINTERNET h = InternetOpenUrlW(net, url.c_str(), nullptr, 0, flags, 0);
    if (!h) {
        wchar_t buf[64];
        wsprintfW(buf, L"cannot open URL (error %u)", GetLastError());
        error = buf;
        InternetCloseHandle(net);
        return false;
    }

    // HTTP のときはステータスコードを確認する
    DWORD code = 0, len = sizeof(code), idx = 0;
    if (HttpQueryInfoW(h, HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER,
                       &code, &len, &idx) && code != 0 && code != 200) {
        wchar_t buf[64];
        wsprintfW(buf, L"server returned HTTP %u", code);
        error = buf;
        InternetCloseHandle(h);
        InternetCloseHandle(net);
        return false;
    }

    HANDLE f = CreateFileW(dest.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        error = L"cannot write the temporary file";
        InternetCloseHandle(h);
        InternetCloseHandle(net);
        return false;
    }

    bool ok = true;
    BYTE buf[16384];
    DWORD got = 0, wrote = 0;
    for (;;) {
        if (!InternetReadFile(h, buf, sizeof(buf), &got)) { ok = false; error = L"download interrupted"; break; }
        if (got == 0) break;
        if (!WriteFile(f, buf, got, &wrote, nullptr) || wrote != got) {
            ok = false; error = L"cannot write the temporary file"; break;
        }
    }

    CloseHandle(f);
    InternetCloseHandle(h);
    InternetCloseHandle(net);
    if (!ok) DeleteFileW(dest.c_str());
    return ok;
}

// URL でもファイルパスでも取得できるようにする
static bool Fetch(const std::wstring& src, const std::wstring& dest, std::wstring& error)
{
    if (IsHttpUrl(src)) return HttpDownload(src, dest, error);

    // UNC パスやローカルパスは単純なコピー
    if (!CopyFileW(src.c_str(), dest.c_str(), FALSE)) {
        wchar_t buf[80];
        wsprintfW(buf, L"cannot copy from the source (error %u)", GetLastError());
        error = buf;
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- 公開関数

void UpdateCleanupOld()
{
    const std::wstring old = ExePath() + L".old";
    if (GetFileAttributesW(old.c_str()) != INVALID_FILE_ATTRIBUTES) {
        DeleteFileW(old.c_str());   // まだ掴まれていれば次回に持ち越す
    }
}

bool UpdateIsRelaunch()
{
    const wchar_t* cmd = GetCommandLineW();
    return cmd && wcsstr(cmd, L"--updated") != nullptr;
}

bool UpdateCheck(const std::wstring& manifestUrl, UpdateInfo& out, std::wstring& error)
{
    out = UpdateInfo{};
    if (manifestUrl.empty()) { error = L"no update source is configured"; return false; }

    const std::wstring tmp = TempFilePath(L"fsu");
    if (tmp.empty()) { error = L"cannot create a temporary file"; return false; }

    if (!Fetch(manifestUrl, tmp, error)) {
        DeleteFileW(tmp.c_str());
        return false;
    }

    wchar_t ver[64] = {}, url[1024] = {}, notes[512] = {};
    GetPrivateProfileStringW(L"fastshot", L"version", L"", ver,   64,   tmp.c_str());
    GetPrivateProfileStringW(L"fastshot", L"url",     L"", url,   1024, tmp.c_str());
    GetPrivateProfileStringW(L"fastshot", L"notes",   L"", notes, 512,  tmp.c_str());
    DeleteFileW(tmp.c_str());

    if (!ver[0]) { error = L"the manifest has no version field"; return false; }

    out.version = ver;
    out.url     = url;
    out.notes   = notes;
    out.newer   = IsNewer(out.version, FASTSHOT_VERSION);

    if (out.newer && out.url.empty()) {
        error = L"the manifest has no download url";
        return false;
    }
    return true;
}

bool UpdateApplyAndRestart(const UpdateInfo& info, std::wstring& error)
{
    if (info.url.empty()) { error = L"no download url"; return false; }

    const std::wstring cur    = ExePath();
    const std::wstring staged = cur + L".new";
    const std::wstring old    = cur + L".old";

    DeleteFileW(staged.c_str());
    if (!Fetch(info.url, staged, error)) return false;

    // 取得したものが本当に実行ファイルか最低限の確認をする
    bool valid = false;
    HANDLE f = CreateFileW(staged.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        LARGE_INTEGER size = {};
        BYTE sig[2] = {};
        DWORD got = 0;
        if (GetFileSizeEx(f, &size) && size.QuadPart > 100 * 1024 &&
            ReadFile(f, sig, 2, &got, nullptr) && got == 2 &&
            sig[0] == 'M' && sig[1] == 'Z') {
            valid = true;
        }
        CloseHandle(f);
    }
    if (!valid) {
        DeleteFileW(staged.c_str());
        error = L"the downloaded file is not a valid executable";
        return false;
    }

    // 実行中の exe は上書きできないが、リネームはできる
    DeleteFileW(old.c_str());
    if (!MoveFileExW(cur.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(staged.c_str());
        wchar_t buf[96];
        wsprintfW(buf, L"cannot replace the running program (error %u)", GetLastError());
        error = buf;
        return false;
    }
    if (!MoveFileExW(staged.c_str(), cur.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(old.c_str(), cur.c_str(), MOVEFILE_REPLACE_EXISTING);   // 元に戻す
        error = L"cannot put the new version in place";
        return false;
    }

    // 新しい版を起動する。--updated を付けて、
    // こちらが終了するまで多重起動チェックを待たせる。
    HINSTANCE r = ShellExecuteW(nullptr, L"open", cur.c_str(), L"--updated",
                                nullptr, SW_SHOWNORMAL);
    if ((INT_PTR)r <= 32) {
        error = L"the new version was installed but could not be started";
        return false;   // 差し替えは済んでいるので、手動で起動すれば使える
    }
    return true;
}
