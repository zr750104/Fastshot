// 編集ウィンドウ（通常のウィンドウ。複数同時に開ける）
//
// src/editor.cpp の移植。自前描画のツールバー・キャンバス・ステータスバーという
// 構成はそのままだが、スクロールは NSScrollView に任せてある。
#import "FSCommon.h"
#import "FSConfig.h"
#import "FSAnnot.h"

@interface FSEditor : NSWindowController

// 「New」ボタン。呼び出し側でこのウィンドウを気にせず撮り直す。
@property (nonatomic, copy) void (^onNewCapture)(FSEditor *editor);
// ウィンドウが閉じられたとき
@property (nonatomic, copy) void (^onClosed)(FSEditor *editor);
// 閉じる際の自動保存を通知する
@property (nonatomic, copy) void (^onAutoSaved)(NSString *path);

- (instancetype)initWithConfig:(FSConfig *)cfg;

// 画像を受け取ってウィンドウを開く。
//   image     : 切り出した画像（画素）
//   pointSize : もとの画面上での大きさ（point）。Retina なら画素の半分。
- (void)openImage:(CGImageRef)image pointSize:(NSSize)pointSize;

@end
