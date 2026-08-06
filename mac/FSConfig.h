// 設定の読み書き (~/Library/Application Support/FastShot/config.ini)
//
// 書式は Windows 版の config.ini と同じ ini 形式。項目名も揃えてあるので、
// 見比べながら手で編集できる。
#import "FSCommon.h"

@interface FSConfig : NSObject

@property (nonatomic) NSUInteger hotkeyMods;   // FSMod の組み合わせ。既定: Control+Option
@property (nonatomic) NSUInteger hotkeyVk;     // Windows の仮想キーコード。既定: 'S'
@property (nonatomic, copy)   NSString *saveDir;
@property (nonatomic) BOOL     autoSave;       // 確定時に PNG 自動保存
@property (nonatomic) BOOL     autoCopy;       // 閉じるときにクリップボードへコピー
@property (nonatomic) BOOL     liveCopy;       // 範囲確定・注釈追加のたびに即コピー

@property (nonatomic, copy)   NSString *updateUrl;
@property (nonatomic) BOOL     checkOnStartup; // mac 版の既定は NO

@property (nonatomic) FSColor  penColor;
@property (nonatomic) int      penWidth;
@property (nonatomic) int      textSize;

+ (NSString *)appSupportDir;
+ (NSString *)configPath;

- (void)load;
- (void)save;

// "⌃⌥S" のような表示用文字列
- (NSString *)hotkeyDisplayString;
+ (NSString *)displayStringForMods:(NSUInteger)mods vk:(NSUInteger)vk;

@end
