// 注釈データとその描画（src/annot.h の移植）
//
// 座標はすべて「画像座標」（左上原点・y 下向き）で持つ。
// 描画は反転した NSGraphicsContext を前提にしているので、
// 画面表示でも書き出しでも同じコードが使える。
#import "FSCommon.h"

typedef NS_ENUM(NSInteger, FSTool) {
    FSToolNone = 0,
    FSToolHand,         // 手のひら（描かずに表示位置だけ動かす）
    FSToolPen,          // フリーハンド
    FSToolHighlight,    // 蛍光ペン（半透明の太線）
    FSToolArrow,
    FSToolRect,
    FSToolEllipse,      // 円・楕円
    FSToolStar,         // 爆発したような星形
    FSToolText,
    FSToolBadge,        // 手順を示す番号入りの丸
    FSToolWipe,         // スクリーンショット自体を白く塗りつぶして消す
    FSToolEraseStroke,  // 触れたところだけ消す
    FSToolEraseObject,  // オブジェクト単位で消す
};

static inline BOOL FSIsEraser(FSTool t)
{
    return t == FSToolEraseStroke || t == FSToolEraseObject;
}

// 軌跡（pts）で表すツールか
static inline BOOL FSIsStrokeTool(FSTool t)
{
    return t == FSToolPen || t == FSToolHighlight || t == FSToolWipe;
}

// 消しゴムが塗る色。下の絵を隠すので、画像の外側と同じ白にする。
static inline FSColor FSWipeColor(void) { return FSColorMake(255, 255, 255); }

// 番号バッジの半径。線の太さスライダーに連動させる。
static inline int FSBadgeRadius(int width) { return MAX(14, width * 5); }

// 蛍光ペンの見た目
static const CGFloat kFSHighlightAlpha = 110.0 / 255.0;
static const int     kFSHighlightScale = 3;

// 実際に描かれる線幅
static inline int FSEffectiveWidth(int width, FSTool t)
{
    if (t == FSToolHighlight) return MAX(8,  width * kFSHighlightScale);
    if (t == FSToolWipe)      return MAX(16, width * 5);
    return width;
}

// 消しゴムで開けた穴。図形やテキストを部分的に消すのに使う。
// 描画時にこの円を切り抜くので、形そのものは変えずに済む。
@interface FSHole : NSObject <NSCopying>
@property (nonatomic) CGPoint center;
@property (nonatomic) CGFloat radius;
@end

// ひとつの注釈
@interface FSAnnot : NSObject <NSCopying>
@property (nonatomic) FSTool   tool;
@property (nonatomic) CGPoint  a;        // Arrow / Rect の始点、Text の左上
@property (nonatomic) CGPoint  b;        // Arrow / Rect の終点
@property (nonatomic, strong) NSMutableArray<NSValue *> *pts;   // Pen の軌跡
@property (nonatomic) FSColor  color;
@property (nonatomic) int      width;
@property (nonatomic) int      size;     // Text の文字サイズ
@property (nonatomic) int      num;      // Badge の番号
@property (nonatomic, copy)   NSString *text;
@property (nonatomic) NSSize   ext;      // Text の実測サイズ（画像座標）
@property (nonatomic, strong) NSMutableArray<FSHole *> *holes;

- (void)addPoint:(CGPoint)p;
- (CGPoint)lastPoint;
@end

// 注釈用フォント（描画と実測で同じものを使う）
NSFont *FSAnnotFont(int size);

// テキスト注釈の実寸を測って ext に入れる
void FSMeasureAnnotText(FSAnnot *an);

// 注釈を描く。scale は表示倍率、off は変換後に足す表示座標のずれ。
void FSDrawAnnot(FSAnnot *an, CGFloat scale, CGFloat offX, CGFloat offY);

// 再描画範囲の計算用（余裕を持たせてある）
NSRect FSAnnotBounds(FSAnnot *an);

// 出力画像の大きさを決めるのに使う実際の描画範囲
NSRect FSAnnotExtent(FSAnnot *an);

// 円・星の輪郭を点列で得る（描画と当たり判定で共用する）
NSArray<NSValue *> *FSShapeOutline(FSAnnot *an);

// 点 p が注釈に触れているか。すでに消された穴の中は「触れていない」と見なす。
BOOL FSAnnotHitTest(FSAnnot *an, CGPoint p, CGFloat tol);

// 穴だらけで見えなくなったか
BOOL FSAnnotErasedAway(FSAnnot *an);

// 図形やテキストに消しゴムの穴を開ける。何も起きなければ NO。
BOOL FSAddHole(FSAnnot *an, CGPoint center, CGFloat r);

// 軌跡から半径 r の円に入る点を取り除き、分割された軌跡を返す。
NSArray<FSAnnot *> *FSEraseFromStroke(FSAnnot *an, CGPoint center, CGFloat r);
