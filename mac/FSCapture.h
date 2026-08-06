// 画面の取り込み
//
// macOS 15 で CGDisplayCreateImage が使えなくなったため ScreenCaptureKit を使う。
// SCK は非同期なので、ホットキーを押してから待たされないよう、
// 事前に取れる情報（SCShareableContent）は起動時に用意しておく。
//
// 座標はすべて AppKit のグローバル座標（point 単位・左下原点）で扱う。
// モニタごとに元の解像度のまま撮っておき、切り出すときに合成する。
// こうすると Retina と非 Retina が混在していても再標本化が起きない。
#import "FSCommon.h"

@interface FSDisplayShot : NSObject
@property (nonatomic) CGDirectDisplayID displayID;
@property (nonatomic) NSRect  frame;    // AppKit グローバル座標 (point)
@property (nonatomic) CGFloat scale;    // 1 point あたりの pixel 数
@property (nonatomic) CGImageRef image; // frame.size * scale の大きさ
@end

@interface FSCapture : NSObject

// 画面収録の許可。無ければシステム設定へ誘導する必要がある。
+ (BOOL)hasPermission;
+ (BOOL)requestPermission;

// 画面構成の取得を先に済ませておく（起動時とモニタ構成の変更時に呼ぶ）
- (void)prewarm;

// 全モニタを撮る。撮れたら YES。
// 自分自身のウィンドウ（編集画面など）は写さないので、隠す必要はない。
- (BOOL)captureAllDisplays;

@property (nonatomic, readonly) NSArray<FSDisplayShot *> *shots;
@property (nonatomic, readonly) NSRect virtualFrame;   // 全モニタを囲む矩形

// 指定範囲を切り出す。戻り値は呼び出し側が CGImageRelease する。
// 複数モニタにまたがる場合は、いちばん精細なモニタに合わせて合成する。
- (CGImageRef)newCroppedImageForRect:(NSRect)globalRect CF_RETURNS_RETAINED;

// 囲んだ内側だけを切り出す（フリーハンド選択用）。外側は白で埋める。
- (CGImageRef)newCroppedImageForPath:(NSBezierPath *)globalPath CF_RETURNS_RETAINED;

@end
