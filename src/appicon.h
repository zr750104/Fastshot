// アプリアイコン
#pragma once
#include "common.h"

// app.rc で埋め込むアイコンのリソースID。
// エクスプローラーはアイコンリソースのうち最小のIDをファイルアイコンに使うため 1 にする。
#define IDI_APP_ICON 1

// 指定サイズのアイコンを作る。不要になったら DestroyIcon すること。
// トレイアイコンとウィンドウアイコンで共通に使う。
HICON MakeAppIcon(int size);

// ウィンドウのタイトルバー / タスクバー / Alt+Tab 用のアイコンを設定する
// 戻り値のアイコンはウィンドウ破棄時に DestroyIcon すること（省略可だが漏れる）
void SetWindowAppIcons(HWND hwnd, HICON* outSmall = nullptr, HICON* outBig = nullptr);

// 指定した点があるモニタの DPI を返す（取れなければ 96）
UINT GetDpiForPoint(POINT pt);

// DPI に合わせた十字カーソルを生成する。
// システムカーソルは拡大でぼやけるため、必要な実寸で自前に描く。
// 不要になったら DestroyCursor すること。
HCURSOR MakeCrosshairCursor(int size);
