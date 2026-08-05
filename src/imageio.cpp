#include "imageio.h"
#include <objbase.h>
#include <shlobj.h>
#include <wincodec.h>

// COM ポインタの簡易解放
template <class T>
static void SafeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

bool CopyBitmapToClipboard(HWND owner, HBITMAP bmp, int w, int h)
{
    if (!bmp || w <= 0 || h <= 0) return false;

    // 24bpp ボトムアップ DIB に変換する。32bpp のままだと
    // アルファを 0 と解釈して真っ黒に貼り付けるアプリがあるため。
    const int    stride  = ((w * 3 + 3) & ~3);
    const size_t imgSize = (size_t)stride * h;

    BITMAPINFOHEADER bih = {};
    bih.biSize        = sizeof(BITMAPINFOHEADER);
    bih.biWidth       = w;
    bih.biHeight      = h;          // 正値 = ボトムアップ
    bih.biPlanes      = 1;
    bih.biBitCount    = 24;
    bih.biCompression = BI_RGB;
    bih.biSizeImage   = (DWORD)imgSize;

    HGLOBAL hg = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + imgSize);
    if (!hg) return false;

    BYTE* p = (BYTE*)GlobalLock(hg);
    if (!p) { GlobalFree(hg); return false; }

    memcpy(p, &bih, sizeof(bih));

    BITMAPINFO bi = {};
    bi.bmiHeader = bih;
    HDC screen = GetDC(nullptr);
    int lines = GetDIBits(screen, bmp, 0, h, p + sizeof(BITMAPINFOHEADER), &bi, DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen);
    GlobalUnlock(hg);

    if (lines == 0) { GlobalFree(hg); return false; }

    // クリップボードマネージャ等が一時的に握っていることがあるので数回試す
    bool opened = false;
    for (int i = 0; i < 6 && !opened; ++i) {
        opened = OpenClipboard(owner) != FALSE;
        if (!opened) Sleep(15);
    }
    if (!opened) { GlobalFree(hg); return false; }
    EmptyClipboard();
    if (!SetClipboardData(CF_DIB, hg)) {
        CloseClipboard();
        GlobalFree(hg);   // 所有権が移っていないので自分で解放
        return false;
    }
    CloseClipboard();
    return true; // 成功時のメモリ所有権はクリップボードに移る
}

bool SavePng(HBITMAP bmp, int w, int h, const std::wstring& path, HRESULT* err)
{
    if (err) *err = S_OK;
    if (!bmp || w <= 0 || h <= 0 || path.empty()) {
        if (err) *err = E_INVALIDARG;
        return false;
    }

    IWICImagingFactory*     factory = nullptr;
    IWICBitmap*             src     = nullptr;
    IWICStream*             stream  = nullptr;
    IWICBitmapEncoder*      encoder = nullptr;
    IWICBitmapFrameEncode*  frame   = nullptr;
    IPropertyBag2*          props   = nullptr;
    bool ok = false;

    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) goto done;

    // アルファは無視（画面キャプチャは常に不透明）
    hr = factory->CreateBitmapFromHBITMAP(bmp, nullptr, WICBitmapIgnoreAlpha, &src);
    if (FAILED(hr)) goto done;

    hr = factory->CreateStream(&stream);
    if (FAILED(hr)) goto done;
    hr = stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE);
    if (FAILED(hr)) goto done;

    hr = factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (FAILED(hr)) goto done;
    hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
    if (FAILED(hr)) goto done;

    hr = encoder->CreateNewFrame(&frame, &props);
    if (FAILED(hr)) goto done;
    hr = frame->Initialize(props);
    if (FAILED(hr)) goto done;

    hr = frame->SetSize((UINT)w, (UINT)h);
    if (FAILED(hr)) goto done;

    {
        WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
        frame->SetPixelFormat(&fmt); // 近い形式に丸められても続行して問題ない
    }

    hr = frame->WriteSource(src, nullptr);
    if (FAILED(hr)) goto done;

    hr = frame->Commit();
    if (FAILED(hr)) goto done;
    hr = encoder->Commit();
    if (FAILED(hr)) goto done;

    ok = true;

done:
    if (!ok && err) *err = hr;
    SafeRelease(props);
    SafeRelease(frame);
    SafeRelease(encoder);
    SafeRelease(stream);
    SafeRelease(src);
    SafeRelease(factory);
    return ok;
}

bool EnsureDirectory(const std::wstring& dir)
{
    if (dir.empty()) return false;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return true;
    int r = SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return r == ERROR_SUCCESS || r == ERROR_ALREADY_EXISTS || r == ERROR_FILE_EXISTS;
}

std::wstring MakeTimestampPath(const std::wstring& dir)
{
    SYSTEMTIME st;
    GetLocalTime(&st);

    wchar_t name[64];
    wsprintfW(name, L"%04d-%02d-%02d_%02d%02d%02d.png",
              st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    std::wstring path = dir;
    if (!path.empty() && path.back() != L'\\') path += L'\\';
    path += name;

    // 同一秒に複数枚撮った場合は連番を付ける
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        for (int i = 2; i < 1000; ++i) {
            wchar_t name2[64];
            wsprintfW(name2, L"%04d-%02d-%02d_%02d%02d%02d_%d.png",
                      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, i);
            std::wstring p2 = dir;
            if (!p2.empty() && p2.back() != L'\\') p2 += L'\\';
            p2 += name2;
            if (GetFileAttributesW(p2.c_str()) == INVALID_FILE_ATTRIBUTES) return p2;
        }
    }
    return path;
}
