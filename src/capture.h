// 画面キャプチャ
#pragma once
#include "common.h"

// 32bpp トップダウン DIB セクション
struct Dib {
    HBITMAP bmp  = nullptr;
    void*   bits = nullptr;
    int     w    = 0;
    int     h    = 0;

    void Reset();
    bool Valid() const { return bmp != nullptr; }
};

// 指定サイズの 32bpp DIB を作る
bool CreateDib32(int w, int h, Dib& out);

// 仮想画面（全モニタ）のキャプチャ結果
struct Capture {
    Dib shot;        // 元画像
    Dib dimmed;      // 減光済み画像（選択範囲外の描画に使う）
    int originX = 0; // 仮想画面左上のスクリーン座標
    int originY = 0;
    int w = 0;
    int h = 0;

    void Reset();
};

// 仮想画面全体をキャプチャし、減光版も同時に用意する。
// バッファはサイズが変わらない限り再利用されるので 2 回目以降さらに速い。
bool CaptureScreen(Capture& cap);
