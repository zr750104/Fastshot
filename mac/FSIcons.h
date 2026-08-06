// ツールバーのアイコンと配色（src/editor.cpp のアイコン描画部の移植）
//
// アイコンは 24 単位のグリッド上で設計し、実寸へ拡大して描く。
// 元の実装と同じ形にしてあるので、Windows 版と並べても違和感が無い。
#import "FSCommon.h"

// ---- ボタンの識別子 -----------------------------------------
typedef NS_ENUM(NSInteger, FSBtn) {
    FSBtnNew = 1, FSBtnHand, FSBtnPen, FSBtnMark, FSBtnErase, FSBtnDel, FSBtnWipe,
    FSBtnArrow, FSBtnBox, FSBtnCircle, FSBtnStar, FSBtnText, FSBtnBadge, FSBtnFrame,
    FSBtnUndo, FSBtnRedo, FSBtnSave, FSBtnSaveAs, FSBtnCopy,
};
static const NSInteger FSBtnFit        = 80;    // ウィンドウに合わせる（右クリックメニュー専用）
static const NSInteger FSBtnZoom100    = 81;    // 原寸（同上）
static const NSInteger FSBtnWidth      = 90;    // 線の太さスライダー
static const NSInteger FSBtnSwatchBase = 100;   // 色見本は 100 + パレット添字

// ---- 配色（ライト / ダークの両方に追従する）------------------
NSColor *FSUiBg(void);
NSColor *FSUiBorder(void);
NSColor *FSUiText(void);
NSColor *FSUiSubText(void);
NSColor *FSUiHover(void);
NSColor *FSUiActive(void);
NSColor *FSUiActiveEdge(void);
NSColor *FSCanvasBg(void);

// ---- パレット -----------------------------------------------
extern const int      FSPaletteCount;
FSColor   FSPaletteColor(int index);
NSString *FSPaletteName(int index);

// ボタンの表示名（無ければ nil）
NSString *FSBtnLabel(NSInteger id);

// アイコンを描く。反転した座標系（y 下向き）を前提にしている。
void FSDrawIcon(NSInteger btnId, NSRect box, NSColor *color);

// メニューバー用のアイコン（テンプレート画像なので明暗に自動追従する）
NSImage *FSMakeStatusItemImage(CGFloat size);

// 範囲選択中の十字カーソル
NSCursor *FSCrosshairCursor(void);
