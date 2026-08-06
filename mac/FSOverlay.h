// 全画面オーバーレイ（範囲選択のみ。編集は FSEditor が受け持つ）
//
// Windows 版は仮想画面全体を覆う 1 枚のウィンドウだが、macOS では
// モニタごとにウィンドウを出す。こうすると Retina と非 Retina が混ざっていても
// それぞれの解像度のまま表示でき、拡大縮小によるにじみが出ない。
// 選択範囲は AppKit のグローバル座標で 1 つだけ持つので、モニタをまたいで選べる。
#import "FSCommon.h"
#import "FSCapture.h"

typedef NS_ENUM(NSInteger, FSOverlayMode) {
    FSOverlayModeRect = 0,   // 四角く選ぶ
    FSOverlayModeFree,       // 囲んで選ぶ
};

@interface FSOverlay : NSObject

// 範囲が確定したとき。画像は呼び出し先で CGImageRetain すること。
// pointSize は選んだ範囲の画面上での大きさ（point）。Retina では画素数の半分になる。
@property (nonatomic, copy) void (^onSelected)(CGImageRef image, NSSize pointSize);
// Esc などで中止したとき
@property (nonatomic, copy) void (^onCancelled)(void);

- (instancetype)initWithCapture:(FSCapture *)capture;

- (void)beginWithMode:(FSOverlayMode)mode;
- (void)cancel;

@property (nonatomic, readonly) BOOL visible;

@end
