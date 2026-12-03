// 設定の読み書き (%APPDATA%\FastShot\config.ini)
#pragma once
#include "common.h"

// 更新の案内板（latest.ini）の既定の置き場所。
// リポジトリに直接置いてあるものを見る。リリースを作らなくても更新が配れる。
inline constexpr const wchar_t* kDefaultUpdateUrl =
    L"https://raw.githubusercontent.com/zr750104/Fastshot/main/dist/latest.ini";

struct Config {
    UINT         hotkeyMods = MOD_CONTROL | MOD_ALT; // 既定: Ctrl+Alt+S
    UINT         hotkeyVk   = 'S';
    std::wstring saveDir;                            // 既定: ピクチャ\Screenshots
    bool         autoSave   = true;                  // 確定時に PNG 自動保存
    bool         autoCopy   = true;                  // 確定時にクリップボードへコピー
    bool         liveCopy   = true;                  // 範囲確定・注釈追加のたびに即コピー

    // 自動アップデート。既定で公式の配布元を見に行くので、
    // exe をコピーしただけの PC でも更新が効く。
    // config.ini の [update] url= で別の場所（社内共有フォルダなど）に変えられる。
    // 更新を止めたいときは checkOnStartup=0 にする。
    std::wstring updateUrl = kDefaultUpdateUrl;
    bool         checkOnStartup = true;
    COLORREF     penColor   = RGB(255, 60, 60);      // 注釈の色
    int          penWidth   = 3;                     // 注釈の線幅
    int          textSize   = 20;                    // 注釈テキストの文字サイズ(px)
    // 筆圧の効き方。1.0 で筆圧どおり。
    // 1 より小さいと軽い筆圧でも太くなり（柔らかい）、大きいと強く押さないと太くならない（硬い）。
    double       pressureCurve = 1.0;
};

std::wstring GetAppDataDir();
std::wstring GetConfigPath();
void         LoadConfig(Config& cfg);
void         SaveConfig(const Config& cfg);

// "Ctrl+Alt+S" のような表示用文字列を作る
std::wstring HotkeyToString(UINT mods, UINT vk);
