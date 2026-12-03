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
    Mosaic,       // 範囲の画像を粗いマス目にして隠す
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

// 筆圧（0〜65535 で保持）を線幅の倍率にする。中くらいの筆圧でスライダーどおりの太さ。
// 値は 16 ビットで持つので、ペンが返す段階をそのまま失わずに使える。
constexpr double kPressureMin = 0.2;
constexpr double kPressureMax = 1.8;
inline double PressureScale(WORD p) { return kPressureMin + (kPressureMax - kPressureMin) * p / 65535.0; }

// ペンの傾き（0〜90 度）を線幅の倍率にする。
// 鉛筆を寝かせたときのように、傾けるほど太くなる。60 度で最大。
constexpr double kTiltGain    = 1.0;   // 最大で 1 + kTiltGain 倍
constexpr double kTiltFullDeg = 60.0;
inline double TiltScale(BYTE deg) { return 1.0 + kTiltGain * std::min(1.0, deg / kTiltFullDeg); }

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
    std::vector<WORD>  prs;          // Pen の筆圧 0〜65535（pts と同じ数。空なら使わない）
    std::vector<BYTE>  tlt;          // Pen の傾き 0〜90 度（同上）
    COLORREF           color = RGB(255, 60, 60);
    int                width = 3;
    int                size  = 20;   // Text の文字サイズ
    int                num   = 0;    // Badge の番号
    std::wstring       text;
    SIZE               ext   = {};   // Text の実測サイズ（画像座標）
    std::vector<Hole>  holes;        // 部分的に消された箇所
    bool               grow  = false; // 画像の外へ広げてよいか（Outside がオンのとき作ったもの）
};

// 筆圧付き・傾き付きの線か
inline bool HasPressure(const Annot& an)
{
    return an.tool == Tool::Pen && !an.prs.empty() && an.prs.size() == an.pts.size();
}
inline bool HasTilt(const Annot& an)
{
    return an.tool == Tool::Pen && !an.tlt.empty() && an.tlt.size() == an.pts.size();
}
inline bool HasVariableWidth(const Annot& an) { return HasPressure(an) || HasTilt(an); }

// i 番目の点での線幅の倍率（筆圧 × 傾き）
inline double StrokeScaleAt(const Annot& an, size_t i)
{
    double s = 1.0;
    if (HasPressure(an)) s *= PressureScale(an.prs[i]);
    if (HasTilt(an))     s *= TiltScale(an.tlt[i]);
    return s;
}

// 筆圧・傾きを考えたときの最大の線幅（当たり判定や描き直し範囲に使う）
inline int MaxStrokeWidth(const Annot& an)
{
    // 実際に記録された筆圧・傾きのうち一番太いところで見積もる
    double top = 1.0;
    if (HasVariableWidth(an)) {
        top = 0.0;
        for (size_t i = 0; i < an.pts.size(); ++i) top = std::max(top, StrokeScaleAt(an, i));
    }
    return (int)(EffectiveWidth(an.width, an.tool) * top + 0.999);
}

// モザイクの 1 マスの大きさ（画像座標）。表示倍率では変えないので、画面と保存結果が同じになる。
// 細かすぎると元の文字が読めてしまうので、10px より小さくしない。
inline int MosaicBlock(int width) { return std::max(10, width * 4); }

// モザイクの元にする画像（32bpp・上から下の並び）。描く直前に編集画面が設定する。
void SetMosaicSource(const void* bits, int w, int h);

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
