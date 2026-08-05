// ショートカットキー設定ダイアログ
#pragma once
#include "common.h"

// キー入力でショートカットを設定させる。
// OK が押されたら true を返し、mods / vk に RegisterHotKey 用の値を格納する。
// mods / vk は入力時点の現在値を初期表示に使う。
bool ShowHotkeyDialog(HINSTANCE inst, HWND owner, UINT& mods, UINT& vk);
