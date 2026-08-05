// クリップボードコピーと PNG 保存
#pragma once
#include "common.h"

// 32bpp DIB をクリップボードへ（互換性重視で 24bpp CF_DIB として渡す）
bool CopyBitmapToClipboard(HWND owner, HBITMAP bmp, int w, int h);

// PNG として保存（WIC 使用）。呼び出し前に CoInitialize が必要。
// err に失敗した箇所の HRESULT を受け取れる（原因究明用）。
bool SavePng(HBITMAP bmp, int w, int h, const std::wstring& path, HRESULT* err = nullptr);

// 保存先フォルダを（必要なら再帰的に）作る
bool EnsureDirectory(const std::wstring& dir);

// "2026-08-01_143022.png" 形式のフルパスを作る
std::wstring MakeTimestampPath(const std::wstring& dir);
