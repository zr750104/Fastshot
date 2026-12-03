// FastShot - 共通ヘッダ
#pragma once

// Windows 10 の API（ペン入力など）を使う。MSVC の既定と揃える。
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <algorithm>
#include <string>
#include <vector>

// アプリ内で使うウィンドウメッセージ
#define WM_TRAYICON   (WM_APP + 1)

// ホットキーID
#define HOTKEY_CAPTURE 1

// UI の基本色
constexpr COLORREF kAccent      = RGB(0, 150, 255);   // 選択枠
constexpr COLORREF kBarBack     = RGB(30, 30, 34);    // ツールバー背景
constexpr COLORREF kBarText     = RGB(235, 235, 240); // ツールバー文字
constexpr COLORREF kBarActive   = RGB(0, 120, 215);   // 選択中ボタン

// 画面を覆う減光の強さ (0-255)
constexpr BYTE kDimAlpha = 130;
