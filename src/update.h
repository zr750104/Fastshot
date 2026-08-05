// 自動アップデート
//
// 配布先は config.ini の updateUrl で指定する。次のどちらでもよい。
//   https://example.com/fastshot/latest.ini
//   \\server\share\FastShot\latest.ini
//
// 参照先には次の内容の ini を置く。
//   [fastshot]
//   version=1.2.0
//   url=https://example.com/fastshot/FastShot-1.2.0.exe
//   notes=What changed in this release
//
// url には exe への絶対 URL / UNC パスを書く。
#pragma once
#include "common.h"

#define FASTSHOT_VERSION L"1.2.0"

struct UpdateInfo {
    std::wstring version;   // 配布側のバージョン
    std::wstring url;       // exe の場所
    std::wstring notes;     // 変更点（任意）
    bool         newer = false;
};

// 前回の更新で残った古い exe を掃除する（起動時に呼ぶ）
void UpdateCleanupOld();

// "--updated" 付きで起動されたか（更新直後の再起動）
bool UpdateIsRelaunch();

// マニフェストを取得して新しい版があるか調べる。
// 通信を伴うのでワーカースレッドから呼ぶこと。
bool UpdateCheck(const std::wstring& manifestUrl, UpdateInfo& out, std::wstring& error);

// 新しい exe を取得して自分自身を置き換え、再起動する。
// true を返したら呼び出し側は速やかに終了すること。
bool UpdateApplyAndRestart(const UpdateInfo& info, std::wstring& error);
