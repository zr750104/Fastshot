// 注釈データとその描画
#pragma once
#include "common.h"

enum class Tool {
    None,
    Hand,         // 手のひら（描かずに表示位置だけ動かす）
    Pen,          // フリーハンド
    Highlight,    // 蛍光ペン（半透明の太線）
    Arrow,
    Rect,
    Ellipse,      // 円・楕円
    Star,         // 爆発したような星形
    Text,
    Badge,        // 手順を示す番号入りの丸
    Wipe,         // スクリーンショット自体を白く塗りつぶして消す
    EraseStroke,  // 触れたところだけ消す
    EraseObject,  // オブジェクト単位で消す
};

inline bool IsEraser(Tool t) { return t == Tool::EraseStroke || t == Tool::EraseObject; }

// 軌跡（pts）で表すツールか
inline bool IsStrokeTool(Tool t)
{
    return t == Tool::Pen || t == Tool::Highlight || t == Tool::Wipe;
}

// 消しゴムが塗る色。下の絵を隠すので、画像の外側と同じ白にする。
constexpr COLORREF kWipeColor = RGB(255, 255, 255);

// 番号バッジの半径。線の太さスライダーに連動させる。
inline int BadgeRadius(int width) { return std::max(14, width * 5); }

// 背景の明るさに応じて、番号を白と黒のどちらで書くか決める
inline COLORREF BadgeTextColor(COLORREF bg)
{
    const int lum = (GetRValue(bg) * 299 + GetGValue(bg) * 587 + GetBValue(bg) * 114) / 1000;
    return (lum > 140) ? RGB(20, 20, 20) : RGB(255, 255, 255);
}

// 蛍光ペンの見た目
constexpr BYTE kHighlightAlpha = 110;   // 透過の強さ
constexpr int  kHighlightScale = 3;     // 線幅の倍率（細いと蛍光ペンらしくないため）

// 実際に描かれる線幅
inline int EffectiveWidth(int width, Tool t)
{
    if (t == Tool::Highlight) return std::max(8, width * kHighlightScale);
    if (t == Tool::Wipe)      return std::max(16, width * 5);   // 消しゴムらしい太さ
    return width;
}

// 消しゴムで開けた穴。図形やテキストを部分的に消すのに使う。
// 描画時にこの円を切り抜くので、形そのものは変えずに済む。
struct Hole {
    POINT c = {};
    int   r = 0;
};

// ひとつの注釈。座標はすべて「画像座標」（表示倍率とは無関係）で持つ。
struct Annot {
    Tool               tool  = Tool::None;
    POINT              a     = {};   // Arrow / Rect の始点、Text の左上
    POINT              b     = {};   // Arrow / Rect の終点
    std::vector<POINT> pts;          // Pen の軌跡
    COLORREF           color = RGB(255, 60, 60);
    int                width = 3;
    int                size  = 20;   // Text の文字サイズ
    int                num   = 0;    // Badge の番号
    std::wstring       text;
    SIZE               ext   = {};   // Text の実測サイズ（画像座標）
    std::vector<Hole>  holes;        // 部分的に消された箇所
};

// 注釈用フォントを作る（描画と実測で同じものを使う）
HFONT MakeAnnotFont(int size);

// テキスト注釈の実寸を測って an.ext に入れる
void MeasureAnnotText(Annot& an);

// 注釈を描く。
//   scale : 表示倍率（1.0 で原寸）
//   offX/offY : 変換後に足すクライアント座標のオフセット
void DrawAnnot(HDC dc, const Annot& an, double scale, int offX, int offY);

// 画像座標での外接矩形（再描画範囲の計算用。余裕を持たせてある）
RECT AnnotBounds(const Annot& an);

// 画像座標での実際の描画範囲（出力画像の大きさを決めるのに使う）
RECT AnnotExtent(const Annot& an);

// 円・星の輪郭を点列で得る（描画と当たり判定で共用する）
std::vector<POINT> ShapeOutline(const Annot& an);

// 点 p が注釈に触れているか（tol は消しゴムの半径など）。
// すでに消された穴の中は「触れていない」と見なす。
bool AnnotHitTest(const Annot& an, POINT p, double tol);

// 穴だらけで見えなくなったか（消し切ったものを片付けるのに使う）
bool AnnotErasedAway(const Annot& an);

// 図形やテキストに消しゴムの穴を開ける。
// 触れていない、あるいはすでに消えている場合は false を返し、何もしない。
bool AddHole(Annot& an, POINT center, double r);

// 軌跡から半径 r の円に入る点を取り除き、分割された軌跡を返す。
// 何も消えなければ元の 1 本をそのまま返す。
std::vector<Annot> EraseFromStroke(const Annot& an, POINT center, double r);
