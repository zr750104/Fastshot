// グローバルホットキー（Carbon の RegisterEventHotKey を使う）
//
// キーの持ち方は Windows 版の config.ini と揃えてある。
// 設定ファイルには Windows の仮想キーコードで書き、使うときに macOS の
// キーコードへ変換する。こうすると両方の config.ini を見比べられる。
#import "FSCommon.h"

@interface FSHotkey : NSObject

// 登録し直す。取れなければ NO（他のアプリが使っている）。
+ (BOOL)registerMods:(NSUInteger)mods vk:(NSUInteger)vk handler:(void (^)(void))handler;
+ (void)unregister;

// Windows の仮想キーコード <-> macOS のキーコード
+ (UInt32)macKeyCodeForVk:(NSUInteger)vk;      // 未対応なら UINT32_MAX
+ (NSUInteger)vkForMacKeyCode:(UInt32)code;    // 未対応なら 0

// ショートカット設定の小窓。決まったら YES を返して mods/vk を書き換える。
+ (BOOL)runRecorderWithMods:(NSUInteger *)mods vk:(NSUInteger *)vk;

@end
