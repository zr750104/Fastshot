#include "editor.h"
#include "imageio.h"
#include "appicon.h"
#include <commctrl.h>
#include <shobjidl.h>
#include <cmath>

#pragma comment(lib, "comctl32.lib")

#define WM_APP_TEXT_COMMIT (WM_APP + 10)
#define WM_APP_TEXT_CANCEL (WM_APP + 11)

// 長押しで直線に補正するためのタイマー
#define TIMER_STRAIGHTEN 1
// アイコンだけの表示のとき、名前を吹き出しで出すまでの待ち時間
#define TIMER_TIP 2
static const UINT kTipDelayMs = 450;
static const UINT kStraightenMs   = 600;   // 静止と見なすまでの時間
static const int  kStraightenMinPx = 12;   // これ未満の移動では補正しない

// 右ボタンドラッグ 1px あたりの倍率。右で拡大、左で縮小。
// 200px 動かすとおよそ 3.3 倍になる。
static const double kRZoomPerPx = 1.006;

static const wchar_t* kEditorClass = L"FastShotEditor";

// ---- レイアウト定数 -----------------------------------------
static const int SB_H     = 26;   // ステータスバーの高さ
static const int BTN_W    = 52;
static const int BTN_H    = 52;
static const int BTN_PAD  = 4;
static const int CV_MARGIN = 12;  // 画像まわりの余白
static const int ICON     = 24;

// ---- 配色（Windows 11 風のライトテーマ）---------------------
static const COLORREF kUiBg          = RGB(243, 243, 243);
static const COLORREF kUiBorder      = RGB(219, 219, 219);
static const COLORREF kUiText        = RGB(28, 28, 28);
static const COLORREF kUiSubText     = RGB(96, 96, 96);
static const COLORREF kUiHover       = RGB(230, 230, 230);
static const COLORREF kUiActive      = RGB(205, 229, 249);
static const COLORREF kUiActiveEdge  = RGB(0, 120, 215);
static const COLORREF kCanvasBg      = RGB(94, 94, 94);

// ---- ボタン定義 ---------------------------------------------
enum { E_NEW = 1, E_HAND, E_PEN, E_MARK, E_ERASE, E_DEL, E_WIPE, E_ARROW, E_BOX, E_CIRCLE, E_STAR,
       E_TEXT, E_BADGE, E_OUT, E_FRAME, E_UNDO, E_REDO, E_SAVE, E_SAVEAS, E_COPY, E_SHAPE,
       E_MOSAIC };
static const int E_CLOSE       = 79;    // ウィンドウを閉じる（右クリックメニュー専用）
static const int E_FIT         = 80;    // ウィンドウに合わせる（右クリックメニュー専用）
static const int E_ZOOM100     = 81;    // 原寸（同上）
static const int E_WIDTH       = 90;    // 線の太さスライダー
static const int E_SWATCH_BASE = 100;   // 色見本は 100 + パレット添字

// 線の太さの範囲（スライダーで連続的に変えられる）
static const int PEN_MIN = 1;
static const int PEN_MAX = 32;

struct BtnDef { int id; const wchar_t* label; };
static const BtnDef kBtnDefs[] = {
    { E_NEW,   L"New"    },
    { E_HAND,  L"Hand"   },
    { E_PEN,   L"Pen"    },
    { E_MARK,  L"Marker" },
    { E_ERASE, L"Eraser" },
    { E_DEL,   L"Delete" },
    { E_WIPE,  L"Wipe"   },
    { E_MOSAIC, L"Mosaic" },
    { E_SHAPE, L"Shape"  },   // Arrow / Box / Circle / Star をまとめたボタン
    { E_TEXT,   L"Text"   },
    { E_BADGE,  L"Number" },
    { E_OUT,    L"Outside" },
    { E_FRAME,  L"Frame"  },
    { E_UNDO,   L"Undo"    },
    { E_REDO,   L"Redo"    },
    { E_SAVE,   L"Save"    },
    { E_SAVEAS, L"Save As" },
    { E_COPY,   L"Copy"    },
};
static const int kBtnCount = (int)(sizeof(kBtnDefs) / sizeof(kBtnDefs[0]));

// 図形ツールに対応するボタン番号（図形でなければ 0）
static int ShapeBtnId(Tool t)
{
    switch (t) {
    case Tool::Arrow:   return E_ARROW;
    case Tool::Rect:    return E_BOX;
    case Tool::Ellipse: return E_CIRCLE;
    case Tool::Star:    return E_STAR;
    default:            return 0;
    }
}

static const wchar_t* ShapeLabel(Tool t)
{
    switch (t) {
    case Tool::Rect:    return L"Box";
    case Tool::Ellipse: return L"Circle";
    case Tool::Star:    return L"Star";
    default:            return L"Arrow";
    }
}

static const wchar_t* BtnLabel(int id)
{
    for (int i = 0; i < kBtnCount; ++i)
        if (kBtnDefs[i].id == id) return kBtnDefs[i].label;
    return nullptr;
}

// 常時表示する 8 色。クリックで選択する。
static const COLORREF kPalette[] = {
    RGB(230,  50,  50),   // 赤
    RGB(255, 140,   0),   // オレンジ
    RGB(255, 205,   0),   // 黄
    RGB( 30, 180,  90),   // 緑
    RGB(  0, 120, 215),   // 青
    RGB(150,  60, 200),   // 紫
    RGB(255, 255, 255),   // 白
    RGB( 25,  25,  25),   // 黒
};
static const int kPaletteCount = (int)(sizeof(kPalette) / sizeof(kPalette[0]));

// 右クリックメニューで色を選ぶときの名前（kPalette と同じ並び）
static const wchar_t* kPaletteNames[] = {
    L"Red", L"Orange", L"Yellow", L"Green", L"Blue", L"Purple", L"White", L"Black",
};

// 色見本の見た目
static const int SW_SIZE = 24;
static const int SW_GAP  = 3;
static const int SEP_W   = 14;   // 群と群の間の区切り

// 太さスライダー
static const int SLD_W     = 150;   // セル全体の幅
static const int SLD_PAD   = 8;     // セル左端からトラックまで

// =============================================================
//  アイコン描画（24 単位のグリッド上で設計し、実寸へ拡大する）
// =============================================================
namespace {

struct Grid {
    int x, y, sz;
    LONG U(double u) const { return (LONG)lround(u * sz / 24.0); }
    LONG X(double u) const { return x + U(u); }
    LONG Y(double u) const { return y + U(u); }
    int  W(double u) const { return std::max(1, (int)lround(u * sz / 24.0)); }
};

HPEN RoundPen(int width, COLORREF c)
{
    LOGBRUSH lb = {};
    lb.lbStyle = BS_SOLID;
    lb.lbColor = c;
    return ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                        (DWORD)std::max(1, width), &lb, 0, nullptr);
}

void Line(HDC dc, const Grid& g, double x1, double y1, double x2, double y2, double w, COLORREF c)
{
    HPEN pen = RoundPen(g.W(w), c);
    HGDIOBJ op = SelectObject(dc, pen);
    MoveToEx(dc, g.X(x1), g.Y(y1), nullptr);
    LineTo(dc, g.X(x2), g.Y(y2));
    SelectObject(dc, op);
    DeleteObject(pen);
}

void Tri(HDC dc, const Grid& g, double x1, double y1, double x2, double y2, double x3, double y3, COLORREF c)
{
    POINT p[3] = { { g.X(x1), g.Y(y1) }, { g.X(x2), g.Y(y2) }, { g.X(x3), g.Y(y3) } };
    HBRUSH br = CreateSolidBrush(c);
    HPEN   pn = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pn);
    Polygon(dc, p, 3);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pn);
    DeleteObject(br);
}

// New: 切り取り範囲を表すカギ括弧
void IconNew(HDC dc, const Grid& g, COLORREF c)
{
    const double a = 4, b = 20, len = 5, w = 2;
    Line(dc, g, a, a, a + len, a, w, c);  Line(dc, g, a, a, a, a + len, w, c);
    Line(dc, g, b, a, b - len, a, w, c);  Line(dc, g, b, a, b, a + len, w, c);
    Line(dc, g, a, b, a + len, b, w, c);  Line(dc, g, a, b, a, b - len, w, c);
    Line(dc, g, b, b, b - len, b, w, c);  Line(dc, g, b, b, b, b - len, w, c);
}

// Hand: 表示位置を動かす手のひら。手のひら（角丸）＋指４本＋親指の塗り。
void IconHand(HDC dc, const Grid& g, COLORREF c)
{
    // 同じ形を「少し太らせた濃い色」→「元の大きさの白」の順に重ねて縁を作る。
    // 指の間にも濃い色が残るので、3 本の指として読める。
    for (int pass = 0; pass < 2; ++pass) {
        const COLORREF col = (pass == 0) ? c : RGB(255, 255, 255);
        const double   e   = (pass == 0) ? 1.0 : 0.0;   // 縁のぶんだけ広げる

        HBRUSH br = CreateSolidBrush(col);
        HPEN   pn = CreatePen(PS_SOLID, 1, col);
        HGDIOBJ ob = SelectObject(dc, br);
        HGDIOBJ op = SelectObject(dc, pn);
        RoundRect(dc, g.X(7 - e), g.Y(10 - e), g.X(19.5 + e), g.Y(21 + e), g.U(7), g.U(7));
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(pn);
        DeleteObject(br);

        // 指は 3 本に留める。24px では 4 本だと隙間が潰れて塊に見えるため。
        Line(dc, g,  9.6, 12,  9.6, 5.2, 2.4 + e * 2, col);
        Line(dc, g, 13.0, 12, 13.0, 3.8, 2.4 + e * 2, col);
        Line(dc, g, 16.4, 12, 16.4, 5.0, 2.4 + e * 2, col);
        Line(dc, g,  8.0, 16,  4.4, 11.5, 2.6 + e * 2, col);   // 親指
    }
}

// Outside: キャプチャの外にも描けるようにする。
// 内側の実線がキャプチャ範囲、外側の破線が広げられる範囲。
void IconOutside(HDC dc, const Grid& g, COLORREF c)
{
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));

    HPEN dash = CreatePen(PS_DOT, 1, c);
    HGDIOBJ op = SelectObject(dc, dash);
    Rectangle(dc, g.X(2), g.Y(3), g.X(22), g.Y(21));
    SelectObject(dc, op);
    DeleteObject(dash);

    HPEN solid = CreatePen(PS_SOLID, g.W(2.0), c);
    op = SelectObject(dc, solid);
    Rectangle(dc, g.X(8), g.Y(9), g.X(16), g.Y(15));
    SelectObject(dc, op);
    DeleteObject(solid);

    SelectObject(dc, ob);

    // 内から外へ伸びる線（外にも描けることを示す）
    Line(dc, g, 13, 13, 20, 6, 1.8, c);
    Tri(dc, g, 21.5, 4.5, 17.5, 5.5, 20.5, 8.5, c);
}

// Frame: 画像のまわりに付ける枠
void IconFrame(HDC dc, const Grid& g, COLORREF c)
{
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));

    HPEN pen = CreatePen(PS_SOLID, g.W(2.8), c);
    HGDIOBJ op = SelectObject(dc, pen);
    Rectangle(dc, g.X(3.5), g.Y(5), g.X(20.5), g.Y(19));
    SelectObject(dc, op);
    DeleteObject(pen);

    HPEN thin = CreatePen(PS_SOLID, std::max(1, g.W(1.0)), c);
    op = SelectObject(dc, thin);
    Rectangle(dc, g.X(7.5), g.Y(8.5), g.X(16.5), g.Y(15.5));
    SelectObject(dc, op);
    DeleteObject(thin);

    SelectObject(dc, ob);
}

// Pen: フリーハンドを表す波線
void IconPen(HDC dc, const Grid& g, COLORREF c)
{
    POINT p[5] = {
        { g.X(3),  g.Y(16) }, { g.X(7),  g.Y(9) }, { g.X(11), g.Y(16) },
        { g.X(15), g.Y(8) },  { g.X(20), g.Y(14) },
    };
    HPEN pen = RoundPen(g.W(2.4), c);
    HGDIOBJ op = SelectObject(dc, pen);
    Polyline(dc, p, 5);
    SelectObject(dc, op);
    DeleteObject(pen);
}

// Marker: 蛍光ペンで文字をなぞった様子
void IconMarker(HDC dc, const Grid& g, COLORREF c)
{
    Line(dc, g, 3.5, 13, 20.5, 13, 9, RGB(255, 222, 90));   // 蛍光の帯
    Line(dc, g, 5.5, 13, 18.5, 13, 2, c);                   // 下の文字
    Line(dc, g, 5.5, 19, 15.5, 19, 1.6, c);
}

// Eraser: 触れたところを消す消しゴム
void IconEraser(HDC dc, const Grid& g, COLORREF c)
{
    POINT p[4] = {
        { g.X(4),  g.Y(16) }, { g.X(13), g.Y(5) },
        { g.X(20), g.Y(11) }, { g.X(11), g.Y(22) },
    };
    HBRUSH br = CreateSolidBrush(RGB(250, 250, 250));
    HPEN   pn = CreatePen(PS_SOLID, g.W(1.8), c);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pn);
    Polygon(dc, p, 4);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pn);
    DeleteObject(br);
}

// Delete: オブジェクトごと消す
void IconDelete(HDC dc, const Grid& g, COLORREF c)
{
    HPEN pen = CreatePen(PS_SOLID, g.W(1.6), c);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, g.X(4), g.Y(5), g.X(20), g.Y(19));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pen);

    Line(dc, g, 8, 9, 16, 15, 2.2, c);
    Line(dc, g, 16, 9, 8, 15, 2.2, c);
}

// Mosaic: 市松模様のマス目
void IconMosaic(HDC dc, const Grid& g, COLORREF c)
{
    HBRUSH dark  = CreateSolidBrush(c);
    HBRUSH light = CreateSolidBrush(RGB(160, 160, 160));
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
            RECT r = { g.X(4 + x * 4), g.Y(4 + y * 4), g.X(8 + x * 4), g.Y(8 + y * 4) };
            FillRect(dc, &r, ((x + y) % 2) ? light : dark);
        }
    DeleteObject(light);
    DeleteObject(dark);
}

// Wipe: 写真そのものを白く塗って消す。額縁を白い帯が横切る。
void IconWipe(HDC dc, const Grid& g, COLORREF c)
{
    HPEN pen = CreatePen(PS_SOLID, g.W(1.6), c);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, g.X(3), g.Y(5), g.X(21), g.Y(19));    // 写真の枠
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pen);

    Tri(dc, g, 5.5, 17.5, 11, 9, 16.5, 17.5, c);        // 中身（山）

    Line(dc, g, 3, 18.5, 21, 6.5, 6.5, RGB(255, 255, 255));   // 消した跡
    Line(dc, g, 3, 14.5, 21, 2.5, 1.4, c);                    // 跡のふち
    Line(dc, g, 3, 22.5, 21, 10.5, 1.4, c);
}

void IconArrow(HDC dc, const Grid& g, COLORREF c)
{
    Line(dc, g, 4, 20, 16, 8, 2.2, c);
    Tri(dc, g, 20, 4, 12.5, 6, 18, 11.5, c);
}

void IconBox(HDC dc, const Grid& g, COLORREF c)
{
    HPEN pen = CreatePen(PS_SOLID, g.W(2.2), c);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, g.X(4), g.Y(6), g.X(20), g.Y(18));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pen);
}

void IconCircle(HDC dc, const Grid& g, COLORREF c)
{
    HPEN pen = CreatePen(PS_SOLID, g.W(2.2), c);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Ellipse(dc, g.X(4), g.Y(4), g.X(20), g.Y(20));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pen);
}

// 爆発したような星形
void IconStar(HDC dc, const Grid& g, COLORREF c)
{
    const int spikes = 10;
    const double cx = 12.0, cy = 12.0, R = 8.5, r2 = 4.4;
    POINT p[spikes * 2];
    for (int i = 0; i < spikes * 2; ++i) {
        const double t = 3.14159265358979 * i / spikes - 3.14159265358979 / 2.0;
        const double f = (i % 2 == 0) ? R : r2;
        p[i] = { g.X(cx + f * std::cos(t)), g.Y(cy + f * std::sin(t)) };
    }
    HPEN pen = CreatePen(PS_SOLID, g.W(1.8), c);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Polygon(dc, p, spikes * 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pen);
}

void IconText(HDC dc, const Grid& g, COLORREF c)
{
    HFONT f = CreateFontW(-g.U(19), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HGDIOBJ of = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c);
    RECT r = { g.x, g.y, g.x + g.sz, g.y + g.sz };
    DrawTextW(dc, L"T", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, of);
    DeleteObject(f);
}

// Undo: 反時計回りの円弧 + 下向きの矢じり
void IconUndo(HDC dc, const Grid& g, COLORREF c)
{
    HPEN pen = RoundPen(g.W(2.2), c);
    HGDIOBJ op = SelectObject(dc, pen);
    Arc(dc, g.X(5), g.Y(6), g.X(19), g.Y(20),
        g.X(19), g.Y(13),      // 開始（右）
        g.X(5),  g.Y(13));     // 終了（左）: 上を通って反時計回り
    SelectObject(dc, op);
    DeleteObject(pen);
    Tri(dc, g, 5, 18.5, 1.6, 12, 8.4, 12, c);
}

// Redo: Undo と同じ円弧で、矢じりを右に付ける
void IconRedo(HDC dc, const Grid& g, COLORREF c)
{
    HPEN pen = RoundPen(g.W(2.2), c);
    HGDIOBJ op = SelectObject(dc, pen);
    Arc(dc, g.X(5), g.Y(6), g.X(19), g.Y(20),
        g.X(19), g.Y(13),
        g.X(5),  g.Y(13));
    SelectObject(dc, op);
    DeleteObject(pen);
    Tri(dc, g, 19, 18.5, 22.4, 12, 15.6, 12, c);
}

// Number: 手順を示す番号入りの丸
void IconBadge(HDC dc, const Grid& g, COLORREF c)
{
    HBRUSH br = CreateSolidBrush(c);
    HPEN   pn = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pn);
    Ellipse(dc, g.X(3), g.Y(3), g.X(21), g.Y(21));
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pn);
    DeleteObject(br);

    HFONT f = CreateFontW(-g.U(15), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    HGDIOBJ of = SelectObject(dc, f);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    RECT r = { g.x, g.y, g.x + g.sz, g.y + g.sz };
    DrawTextW(dc, L"1", -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(dc, of);
    DeleteObject(f);
}

// Save: 下向き矢印 + 受け皿の線
void IconSave(HDC dc, const Grid& g, COLORREF c)
{
    Line(dc, g, 12, 3.5, 12, 13, 2.2, c);
    Tri(dc, g, 12, 18, 7, 12, 17, 12, c);
    Line(dc, g, 4.5, 20.5, 19.5, 20.5, 2.2, c);
}

// Copy: 2 枚の重なった紙
// Save As: 保存 + ペン先（名前を付けて保存）
void IconSaveAs(HDC dc, const Grid& g, COLORREF c)
{
    Line(dc, g, 9, 4, 9, 12, 2.0, c);
    Tri(dc, g, 9, 16.5, 4.5, 11, 13.5, 11, c);
    Line(dc, g, 3, 20.5, 21, 20.5, 2.0, c);
    // ペン先
    Line(dc, g, 15, 11, 20.5, 5.5, 2.0, c);
    Tri(dc, g, 22, 4, 18.5, 4.5, 21.5, 7.5, c);
}

void IconCopy(HDC dc, const Grid& g, COLORREF c)
{
    HPEN pen = CreatePen(PS_SOLID, g.W(2), c);
    HGDIOBJ op = SelectObject(dc, pen);

    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, g.X(4), g.Y(3), g.X(15), g.Y(16));   // 奥
    SelectObject(dc, ob);

    HBRUSH fill = CreateSolidBrush(kUiBg);              // 手前（奥を隠す）
    ob = SelectObject(dc, fill);
    Rectangle(dc, g.X(9), g.Y(8), g.X(20), g.Y(21));
    SelectObject(dc, ob);
    DeleteObject(fill);

    SelectObject(dc, op);
    DeleteObject(pen);
}

void DrawIcon(HDC dc, int id, const Grid& g, COLORREF c)
{
    switch (id) {
    case E_NEW:   IconNew(dc, g, c);    break;
    case E_HAND:  IconHand(dc, g, c);   break;
    case E_PEN:   IconPen(dc, g, c);    break;
    case E_MARK:  IconMarker(dc, g, c); break;
    case E_ERASE: IconEraser(dc, g, c); break;
    case E_DEL:   IconDelete(dc, g, c); break;
    case E_WIPE:  IconWipe(dc, g, c);   break;
    case E_MOSAIC: IconMosaic(dc, g, c); break;
    case E_ARROW: IconArrow(dc, g, c); break;
    case E_BOX:    IconBox(dc, g, c);    break;
    case E_CIRCLE: IconCircle(dc, g, c); break;
    case E_STAR:   IconStar(dc, g, c);   break;
    case E_TEXT:  IconText(dc, g, c);  break;
    case E_BADGE: IconBadge(dc, g, c); break;
    case E_OUT:   IconOutside(dc, g, c); break;
    case E_FRAME: IconFrame(dc, g, c); break;
    case E_UNDO:  IconUndo(dc, g, c);  break;
    case E_REDO:  IconRedo(dc, g, c);  break;
    case E_SAVE:  IconSave(dc, g, c);  break;
    case E_SAVEAS: IconSaveAs(dc, g, c); break;
    case E_COPY:  IconCopy(dc, g, c);  break;
    default: break;
    }
}

// 色見本ひとつ。選択中のものはリングで囲む。
void DrawSwatch(HDC dc, const RECT& rc, COLORREF color, bool selected, bool hovered)
{
    RECT r = rc;

    if (selected) {
        HPEN   pn = CreatePen(PS_SOLID, 2, kUiActiveEdge);
        HGDIOBJ op = SelectObject(dc, pn);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Ellipse(dc, r.left, r.top, r.right, r.bottom);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(pn);
        InflateRect(&r, -4, -4);
    } else if (hovered) {
        InflateRect(&r, -2, -2);
    } else {
        InflateRect(&r, -3, -3);
    }

    HBRUSH br = CreateSolidBrush(color);
    HPEN   pn = CreatePen(PS_SOLID, 1, RGB(130, 130, 130));
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pn);
    Ellipse(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(pn);
    DeleteObject(br);
}

// 太さスライダーのセルを描く
void DrawWidthSlider(HDC dc, const RECT& cell, int value, COLORREF penColor,
                     HFONT labelFont, bool hovered, bool showLabel)
{
    const int cellW  = (int)(cell.right - cell.left);
    const int pad    = std::max(4, cellW * SLD_PAD / SLD_W);
    const int trackLen = std::max(30, cellW - pad * 2 - 40);
    const int trackY = showLabel ? (cell.top + 16)
                                 : (cell.top + (int)(cell.bottom - cell.top) / 2);
    const int tx0 = cell.left + pad;
    const int tx1 = tx0 + trackLen;

    // トラック
    RECT track = { tx0, trackY - 2, tx1, trackY + 2 };
    HBRUSH tb = CreateSolidBrush(hovered ? RGB(190, 190, 190) : RGB(205, 205, 205));
    FillRect(dc, &track, tb);
    DeleteObject(tb);

    // つまみ
    const double t = (double)(value - PEN_MIN) / (double)(PEN_MAX - PEN_MIN);
    const int tx = tx0 + (int)lround(t * trackLen);
    const int r  = 7;
    HBRUSH kb = CreateSolidBrush(kUiActiveEdge);
    HPEN   kp = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
    HGDIOBJ ob = SelectObject(dc, kb);
    HGDIOBJ op = SelectObject(dc, kp);
    Ellipse(dc, tx - r, trackY - r, tx + r, trackY + r);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(kp);
    DeleteObject(kb);

    // 実際の太さの見本（太すぎるとセルに収まらないので表示は頭打ちにする）
    const int sampleThick = std::min(value, 14);
    LOGBRUSH lb = {};
    lb.lbStyle = BS_SOLID;
    lb.lbColor = penColor;
    HPEN sp = ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND,
                           (DWORD)std::max(1, sampleThick), &lb, 0, nullptr);
    HGDIOBJ osp = SelectObject(dc, sp);
    MoveToEx(dc, tx1 + 16, trackY, nullptr);
    LineTo(dc, cell.right - 8, trackY);
    SelectObject(dc, osp);
    DeleteObject(sp);

    if (!showLabel) return;

    // ラベル
    wchar_t buf[32];
    wsprintfW(buf, L"Width  %d px", value);
    HGDIOBJ of = SelectObject(dc, labelFont);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, kUiText);
    RECT tr = { cell.left, cell.top + 5 + ICON + 1, cell.right, cell.bottom - 2 };
    DrawTextW(dc, buf, -1, &tr, DT_CENTER | DT_SINGLELINE | DT_TOP);
    SelectObject(dc, of);
}

// 等倍でツールバーが必要とする幅
int ToolbarNaturalWidth()
{
    return BTN_PAD + kBtnCount * (BTN_W + BTN_PAD)
         + SEP_W + kPaletteCount * (SW_SIZE + SW_GAP)
         + SEP_W + SLD_W + BTN_PAD;
}

// これ以上は縮めない（押せなくなるため）
static const double kToolbarMinScale = 0.5;

int ToolbarMinWidth()
{
    return (int)(ToolbarNaturalWidth() * kToolbarMinScale) + 8;
}

} // namespace

// =============================================================
//  生成・破棄
// =============================================================

Editor::~Editor()
{
    Destroy();
}

bool Editor::Create(HINSTANCE inst, Config* cfg)
{
    inst_ = inst;
    cfg_  = cfg;

    curArrow_ = LoadCursor(nullptr, IDC_ARROW);
    // 掴んで動かせることが伝わる四方向カーソル（Windows 共通のもの）
    curHand_  = LoadCursor(nullptr, IDC_SIZEALL);

    // 複数のウィンドウを開けるようにクラス登録は 1 回だけ行う
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc = { sizeof(wc) };
        wc.lpfnWndProc   = WndProcThunk;
        wc.hInstance     = inst;
        wc.hCursor       = curArrow_;
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kEditorClass;
        wc.style         = CS_DBLCLKS;
        if (!RegisterClassExW(&wc)) return false;
        registered = true;
    }

    hwnd_ = CreateWindowExW(
        0, kEditorClass, L"FastShot",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN | WS_HSCROLL | WS_VSCROLL,
        CW_USEDEFAULT, CW_USEDEFAULT, 900, 640,
        nullptr, nullptr, inst, this);
    if (!hwnd_) return false;

    // タイトルバー・タスクバー・Alt+Tab にトレイと同じアイコンを出す
    SetWindowAppIcons(hwnd_, &iconSmall_, &iconBig_);

    labelFont_ = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    uiFont_ = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                          CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    return true;
}

void Editor::Destroy()
{
    // 先にウィンドウを畳む。hwnd_ は WM_NCDESTROY の中で nullptr になる。
    onClosed = nullptr;        // 自分から壊す場合は通知しない
    if (hwnd_) DestroyWindow(hwnd_);

    if (imgDC_)  { SelectObject(imgDC_, imgOld_); DeleteDC(imgDC_); imgDC_ = nullptr; }
    img_.Reset();
    mosaicSrc_.Reset();
    if (backDC_) { SelectObject(backDC_, backOld_); DeleteDC(backDC_); backDC_ = nullptr; }
    if (backBmp_) { DeleteObject(backBmp_); backBmp_ = nullptr; }
    if (labelFont_) { DeleteObject(labelFont_); labelFont_ = nullptr; }
    if (uiFont_)    { DeleteObject(uiFont_);    uiFont_ = nullptr; }
    if (editFont_)  { DeleteObject(editFont_);  editFont_ = nullptr; }
    if (iconSmall_) { DestroyIcon(iconSmall_); iconSmall_ = nullptr; }
    if (iconBig_)   { DestroyIcon(iconBig_);   iconBig_ = nullptr; }
}

LRESULT CALLBACK Editor::WndProcThunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Editor* self = nullptr;
    if (msg == WM_NCCREATE) {
        CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
        self = (Editor*)cs->lpCreateParams;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
        self->hwnd_ = hwnd;
    } else {
        self = (Editor*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (self) return self->WndProc(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// =============================================================
//  画像の受け取り
// =============================================================

void Editor::Open(HBITMAP img, int w, int h)
{
    if (!img || w <= 0 || h <= 0) { if (img) DeleteObject(img); return; }

    img_.Reset();
    img_.bmp = img;
    img_.w   = w;
    img_.h   = h;
    // モザイクで画素を直接読むので、中身の場所を控える（32bpp・上から下の並びのときだけ）
    {
        DIBSECTION ds = {};
        if (GetObjectW(img, sizeof(ds), &ds) == sizeof(ds) &&
            ds.dsBm.bmBitsPixel == 32)   // 画像は必ず CreateDib32（上から下の並び）で作られる
            img_.bits = ds.dsBm.bmBits;
        else
            img_.bits = nullptr;   // 想定外の形式ならモザイクは描かない
    }

    if (imgDC_) { SelectObject(imgDC_, imgOld_); DeleteDC(imgDC_); }
    imgDC_  = CreateCompatibleDC(nullptr);
    imgOld_ = SelectObject(imgDC_, img_.bmp);

    // 画像の外側にも描けるようにする（大きさに応じて加減する）
    pad_        = std::clamp(std::max(w, h) / 2, 180, 900);  // 描ける限界（ここまで広がる）
    workMargin_ = std::clamp(std::max(w, h) / 12, 40, 120);  // 最初に見せる余白

    annots_.clear();
    history_.clear();
    redo_.clear();
    cur_ = Annot{};
    drawing_ = false;
    erasing_ = false;
    eraserOn_ = false;
    editIndex_  = -1;
    movingAnnot_ = false;
    penEraser_  = false;
    scaleReady_ = false;      // このキャプチャに合わせて倍率を決め直す
    scrollX_ = scrollY_ = 0;
    panning_    = false;
    rzooming_   = false;
    rzoomMoved_ = false;
    tool_ = Tool::Pen;   // 開いた直後からそのまま描き始められるようにする
    hover_ = 0;
    savedPath_.clear();
    frame_   = false;
    outside_ = false;   // 既定ではキャプチャの中だけに描ける
    dirty_ = false;
    status_.clear();

    POINT cur;
    GetCursorPos(&cur);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(MonitorFromPoint(cur, MONITOR_DEFAULTTOPRIMARY), &mi);
    const int workW = mi.rcWork.right - mi.rcWork.left;
    const int workH = mi.rcWork.bottom - mi.rcWork.top;

    // 枠外に描く余地を最初から確保した大きさで開く（画面に収まる範囲で）
    const int minW = ToolbarMinWidth();
    // 画像の大きさに合わせて開く（ツールバーが縮められる下限までは小さくする）
    int clientW = std::clamp(w + CV_MARGIN * 2,
                             minW, std::max(minW, (int)(workW * 0.92)));
    int clientH = std::clamp(62 + h + workMargin_ * 2 + CV_MARGIN * 2 + SB_H,
                             320, (int)(workH * 0.92));

    RECT r = { 0, 0, clientW, clientH };
    AdjustWindowRect(&r, (DWORD)GetWindowLongPtrW(hwnd_, GWL_STYLE), FALSE);
    const int winW = r.right - r.left;
    const int winH = r.bottom - r.top;

    // 複数開いたときに重ならないよう少しずつずらす
    static int cascade = 0;
    const int off = (cascade++ % 6) * 28;

    int x = mi.rcWork.left + (workW - winW) / 2 + off;
    int y = mi.rcWork.top  + (workH - winH) / 2 + off;
    if (x + winW > mi.rcWork.right)  x = mi.rcWork.right - winW;
    if (y + winH > mi.rcWork.bottom) y = mi.rcWork.bottom - winH;

    SetWindowPos(hwnd_, nullptr, x, y, winW, winH, SWP_NOZORDER | SWP_NOACTIVATE);

    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);

    Layout();
    // 収まりきらない場合は中央あたりを表示する（左上に寄らないように）
    {
        const int cw = (int)(canvas_.right - canvas_.left);
        const int chh = (int)(canvas_.bottom - canvas_.top);
        SetScroll(std::max(0, (contentW_ - cw) / 2), std::max(0, (contentH_ - chh) / 2));
    }
    UpdateTitle();
    InvalidateRect(hwnd_, nullptr, FALSE);

    // 撮った直後からすぐ貼り付けられるようにする。
    // 保存もこの時点で行う（確定操作を待たない = 撮り逃しが起きない）。
    SyncClipboard();
    if (cfg_ && cfg_->autoSave) {
        DoSave();
    } else if (cfg_ && cfg_->liveCopy) {
        SetStatus(L"Copied to clipboard - ready to paste");
    }
}

void Editor::Hide()
{
    if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
}

void Editor::Reshow()
{
    if (hwnd_ && img_.Valid()) {
        ShowWindow(hwnd_, SW_SHOW);
        SetForegroundWindow(hwnd_);
    }
}

void Editor::UpdateTitle()
{
    if (!hwnd_) return;

    std::wstring title = L"FastShot";
    if (!savedPath_.empty()) {
        size_t slash = savedPath_.find_last_of(L'\\');
        title += L" - " + (slash == std::wstring::npos ? savedPath_ : savedPath_.substr(slash + 1));
    } else if (img_.Valid()) {
        wchar_t buf[64];
        wsprintfW(buf, L" - %d x %d", img_.w, img_.h);
        title += buf;
    }
    SetWindowTextW(hwnd_, title.c_str());
}

// =============================================================
//  レイアウトと座標変換
// =============================================================

RECT Editor::SheetRect() const
{
    return { -pad_, -pad_, img_.w + pad_, img_.h + pad_ };
}

// スクロールバーの出入りでクライアント領域が変わるため、
// 落ち着くまで数回だけ計算し直す。
void Editor::Layout()
{
    if (inLayout_) return;
    inLayout_ = true;
    for (int pass = 0; pass < 3; ++pass) {
        RECT before, after;
        GetClientRect(hwnd_, &before);
        LayoutCore();
        GetClientRect(hwnd_, &after);
        if (EqualRect(&before, &after)) break;
    }
    inLayout_ = false;
    if (tbLabels_) HideTip();   // ラベルが出る幅に戻ったら吹き出しは不要
}

void Editor::LayoutCore()
{
    RECT rc;
    GetClientRect(hwnd_, &rc);

    // ツールバーの高さは幅に応じて変わるので先に決める
    {
        const int natural = ToolbarNaturalWidth();
        const double sc = (rc.right >= natural) ? 1.0
                        : std::max(kToolbarMinScale, (double)rc.right / natural);
        tbH_ = (sc >= 0.82) ? 62 : (int)lround(38 * std::max(0.75, sc));
    }

    canvas_.left   = 0;
    canvas_.top    = tbH_;
    canvas_.right  = rc.right;
    canvas_.bottom = std::max((LONG)tbH_, rc.bottom - SB_H);

    const int cw = canvas_.right - canvas_.left;
    const int ch = canvas_.bottom - canvas_.top;

    if (img_.Valid() && cw > 0 && ch > 0) {
        const RECT cr = ContentRect();

        // 倍率は最初に一度だけ決める。以後はウィンドウを変えても保持する。
        if (!scaleReady_) {
            const int vw = std::max(1, (int)(cr.right - cr.left));
            const int vh = std::max(1, (int)(cr.bottom - cr.top));
            const double sx = (double)(cw - CV_MARGIN * 2) / vw;
            const double sy = (double)(ch - CV_MARGIN * 2) / vh;
            scale_ = std::min(1.0, std::min(sx, sy));
            if (scale_ < 0.02) scale_ = 0.02;
            scaleReady_ = true;
        }

        contentW_ = std::max(1, (int)lround((double)(cr.right - cr.left) * scale_));
        contentH_ = std::max(1, (int)lround((double)(cr.bottom - cr.top) * scale_));

        scrollX_ = std::clamp(scrollX_, 0, std::max(0, contentW_ - cw));
        scrollY_ = std::clamp(scrollY_, 0, std::max(0, contentH_ - ch));

        // 収まるときは中央寄せ、収まらないときはスクロール位置に従う
        const int contentX = (contentW_ <= cw) ? canvas_.left + (cw - contentW_) / 2
                                               : canvas_.left - scrollX_;
        const int contentY = (contentH_ <= ch) ? canvas_.top + (ch - contentH_) / 2
                                               : canvas_.top - scrollY_;

        dispW_ = std::max(1, (int)lround(img_.w * scale_));
        dispH_ = std::max(1, (int)lround(img_.h * scale_));
        // 画像座標 (0,0) は内容範囲の左上から -cr.left の位置にある
        dispX_ = contentX - (int)lround(cr.left * scale_);
        dispY_ = contentY - (int)lround(cr.top  * scale_);
    }

    // 幅が足りなければツールバー全体を縮める
    const int natural = ToolbarNaturalWidth();
    tbScale_ = (rc.right >= natural) ? 1.0
             : std::max(kToolbarMinScale, (double)rc.right / natural);
    tbLabels_ = (tbScale_ >= 0.82);        // 縮み過ぎたらラベルを省く
    tbH_ = tbLabels_ ? 62 : (int)lround(38 * std::max(0.75, tbScale_));

    auto S = [&](int v) { return std::max(1, (int)lround(v * tbScale_)); };

    const int btnW = S(BTN_W);
    const int btnH = tbLabels_ ? S(BTN_H) : (tbH_ - 6);
    const int pad  = std::max(2, S(BTN_PAD));
    const int sep  = std::max(4, S(SEP_W));
    const int swSz = S(SW_SIZE);
    const int swGp = std::max(2, S(SW_GAP));
    const int sldW = S(SLD_W);

    btns_.clear();
    int x = pad;
    const int y = (tbH_ - btnH) / 2;
    for (int i = 0; i < kBtnCount; ++i) {
        EBtn b;
        b.id = kBtnDefs[i].id;
        b.rc = { x, y, x + btnW, y + btnH };
        btns_.push_back(b);
        x += btnW + pad;
    }

    x += sep;
    const int sy2 = (tbH_ - swSz) / 2;
    for (int i = 0; i < kPaletteCount; ++i) {
        EBtn b;
        b.id     = E_SWATCH_BASE + i;
        b.swatch = true;
        b.color  = kPalette[i];
        b.rc     = { x, sy2, x + swSz, sy2 + swSz };
        btns_.push_back(b);
        x += swSz + swGp;
    }

    // 線の太さスライダー
    x += sep;
    sliderCell_ = { x, y, x + sldW, y + btnH };
    EBtn sl;
    sl.id = E_WIDTH;
    sl.rc = sliderCell_;
    btns_.push_back(sl);

    UpdateScrollBars();
}

// 内容が収まらないときだけバーが現れる（収まればWindowsが自動で隠す）
void Editor::UpdateScrollBars()
{
    if (!hwnd_) return;
    const int cw = std::max(1, (int)(canvas_.right - canvas_.left));
    const int ch = std::max(1, (int)(canvas_.bottom - canvas_.top));

    SCROLLINFO si = {};
    si.cbSize = sizeof(si);
    si.fMask  = SIF_RANGE | SIF_PAGE | SIF_POS;

    si.nMin = 0;
    si.nMax = std::max(0, contentW_ - 1);
    si.nPage = (UINT)cw;
    si.nPos = scrollX_;
    SetScrollInfo(hwnd_, SB_HORZ, &si, TRUE);

    si.nMax = std::max(0, contentH_ - 1);
    si.nPage = (UINT)ch;
    si.nPos = scrollY_;
    SetScrollInfo(hwnd_, SB_VERT, &si, TRUE);
}

void Editor::SetScroll(int x, int y)
{
    const int cw = (int)(canvas_.right - canvas_.left);
    const int ch = (int)(canvas_.bottom - canvas_.top);
    const int nx = std::clamp(x, 0, std::max(0, contentW_ - cw));
    const int ny = std::clamp(y, 0, std::max(0, contentH_ - ch));
    if (nx == scrollX_ && ny == scrollY_) return;
    scrollX_ = nx;
    scrollY_ = ny;
    Layout();
    InvalidateRect(hwnd_, &canvas_, FALSE);
}

// クリック位置から太さを決める（段階を設けず連続的に動かす）
void Editor::SetPenWidthFromX(int clientX)
{
    if (!cfg_) return;
    const int cellW = (int)(sliderCell_.right - sliderCell_.left);
    const int pad   = std::max(4, cellW * SLD_PAD / SLD_W);
    const int track = std::max(30, cellW - pad * 2 - 40);
    const int tx0   = sliderCell_.left + pad;
    double t = (double)(clientX - tx0) / (double)track;
    t = std::clamp(t, 0.0, 1.0);

    const int w = PEN_MIN + (int)lround(t * (PEN_MAX - PEN_MIN));
    if (w == cfg_->penWidth) return;

    cfg_->penWidth = w;
    InvalidateRect(hwnd_, &sliderCell_, FALSE);
}

POINT Editor::ClientToImageRaw(POINT pt) const
{
    return {
        (LONG)lround((pt.x - dispX_) / scale_),
        (LONG)lround((pt.y - dispY_) / scale_),
    };
}

POINT Editor::ClientToImage(POINT pt) const
{
    POINT p = ClientToImageRaw(pt);
    // Outside が入っていれば画像の外側も許可する（負値もありうる）
    const RECT s = DrawableRect();
    p.x = std::clamp(p.x, s.left, s.right);
    p.y = std::clamp(p.y, s.top,  s.bottom);
    return p;
}

POINT Editor::ImageToClient(POINT pt) const
{
    return { (LONG)lround(pt.x * scale_) + dispX_, (LONG)lround(pt.y * scale_) + dispY_ };
}

RECT Editor::ImageRectToClient(const RECT& r) const
{
    POINT tl = ImageToClient({ r.left, r.top });
    POINT br = ImageToClient({ r.right, r.bottom });
    return { tl.x, tl.y, br.x, br.y };
}

// 実際に描ける範囲。
// 通常はキャプチャした範囲（すでに広げてあればその範囲）に限る。
// Outside を押している間だけ、その外側にも描ける。
RECT Editor::DrawableRect(int skipIndex) const
{
    if (outside_) return SheetRect();

    // 描いている最中のもの（と、動かしている最中のもの）は含めない。
    // 含めると許容範囲がそのぶん広がり、動かすほど外へにじみ出てしまう。
    RECT r = { 0, 0, img_.w, img_.h };
    for (int i = 0; i < (int)annots_.size(); ++i) {
        if (i == skipIndex) continue;
        const Annot& an = annots_[i];
        if (!an.grow || an.tool == Tool::Wipe || an.tool == Tool::Mosaic) continue;
        RECT e = AnnotExtent(an);
        UnionRect(&r, &r, &e);
    }
    const RECT s = SheetRect();
    IntersectRect(&r, &r, &s);
    return r;
}

bool Editor::InSheet(POINT clientPt) const
{
    if (!PtInRect(&canvas_, clientPt)) return false;
    const POINT ip = ClientToImageRaw(clientPt);
    const RECT s = DrawableRect();
    return ip.x >= s.left && ip.x <= s.right && ip.y >= s.top && ip.y <= s.bottom;
}

// 出力画像の範囲。何も描かなければ切り抜きそのまま、
// 枠外に描いた場合はその分だけ広がる。
RECT Editor::OutputRect() const
{
    RECT out = { 0, 0, img_.w, img_.h };
    // 画像を広げるのは Outside オンで作った注釈だけ。
    // オフで作ったものは端からはみ出しても切り取られ、画像の大きさは変わらない。
    for (const Annot& an : annots_) {
        if (!an.grow || an.tool == Tool::Wipe || an.tool == Tool::Mosaic) continue;
        RECT e = AnnotExtent(an);
        UnionRect(&out, &out, &e);
    }
    // 描いている最中も広がりが見えるようにする
    if (drawing_ && cur_.grow && cur_.tool != Tool::Wipe && cur_.tool != Tool::Mosaic) {
        RECT e = AnnotExtent(cur_);
        UnionRect(&out, &out, &e);
    }
    const RECT s = SheetRect();
    IntersectRect(&out, &out, &s);
    if (out.right <= out.left || out.bottom <= out.top) out = { 0, 0, img_.w, img_.h };

    // 巨大なキャプチャに目一杯はみ出して描かれた場合の保険。
    // 32bpp で約 256MB を超えるなら元の切り抜き範囲に戻す。
    const long long area = (long long)(out.right - out.left) * (out.bottom - out.top);
    if (area > 64LL * 1024 * 1024) out = { 0, 0, img_.w, img_.h };
    return out;
}

// 表示とスクロールの対象。描いたものに応じて必要な分だけ広がる。
// 何も描いていなければ「画像 + 少しの余白」で収まる。
RECT Editor::ContentRect() const
{
    RECT r = OutputRect();
    // 外に描けるときだけ、描くための余白を見せる。
    // 描けないのに余白があると、使えない空白をスクロールすることになる。
    if (outside_) {
        InflateRect(&r, workMargin_, workMargin_);
        const RECT s = SheetRect();
        IntersectRect(&r, &r, &s);
    }
    return r;
}

void Editor::InvalidateImageRect(const RECT& imgRect)
{
    POINT tl = ImageToClient({ imgRect.left, imgRect.top });
    POINT br = ImageToClient({ imgRect.right, imgRect.bottom });
    RECT r = { tl.x, tl.y, br.x, br.y };
    InflateRect(&r, 6, 6);
    InvalidateRect(hwnd_, &r, FALSE);
}

// =============================================================
//  描画
// =============================================================

void Editor::EnsureBackBuffer()
{
    RECT rc;
    GetClientRect(hwnd_, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    if (backBmp_ && backW_ == rc.right && backH_ == rc.bottom) return;

    if (backDC_) { SelectObject(backDC_, backOld_); DeleteDC(backDC_); backDC_ = nullptr; }
    if (backBmp_) { DeleteObject(backBmp_); backBmp_ = nullptr; }

    HDC screen = GetDC(nullptr);
    backDC_  = CreateCompatibleDC(screen);
    backBmp_ = CreateCompatibleBitmap(screen, rc.right, rc.bottom);
    backOld_ = SelectObject(backDC_, backBmp_);
    backW_ = rc.right;
    backH_ = rc.bottom;
    ReleaseDC(nullptr, screen);
}

void Editor::OnPaint()
{
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd_, &ps);

    EnsureBackBuffer();
    if (backDC_) {
        SaveDC(backDC_);
        IntersectClipRect(backDC_, ps.rcPaint.left, ps.rcPaint.top,
                          ps.rcPaint.right, ps.rcPaint.bottom);
        DrawCanvas(backDC_);
        DrawToolbar(backDC_);
        DrawStatusBar(backDC_);
        DrawTip(backDC_);
        RestoreDC(backDC_, -1);

        BitBlt(hdc, ps.rcPaint.left, ps.rcPaint.top,
               ps.rcPaint.right - ps.rcPaint.left,
               ps.rcPaint.bottom - ps.rcPaint.top,
               backDC_, ps.rcPaint.left, ps.rcPaint.top, SRCCOPY);
    }
    EndPaint(hwnd_, &ps);
}

void Editor::DrawCanvas(HDC dc)
{
    HBRUSH bg = CreateSolidBrush(kCanvasBg);
    FillRect(dc, &canvas_, bg);
    DeleteObject(bg);

    if (!img_.Valid() || !imgDC_) return;

    const RECT out = OutputRect();
    const bool expanded = (out.left < 0 || out.top < 0 ||
                           out.right > img_.w || out.bottom > img_.h);

    // 出力に含まれる範囲だけを白で塗る。
    // 枠外に何も描いていなければ画像と同じ大きさなので、白は見えない。
    RECT outC = ImageRectToClient(out);
    if (expanded) {
        HBRUSH sb = CreateSolidBrush(RGB(255, 255, 255));
        FillRect(dc, &outC, sb);
        DeleteObject(sb);
    }

    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchBlt(dc, dispX_, dispY_, dispW_, dispH_,
               imgDC_, 0, 0, img_.w, img_.h, SRCCOPY);

    if (expanded) {
        // 広がったときだけ、元のキャプチャ範囲を破線で示す
        HPEN dash = CreatePen(PS_DOT, 1, RGB(160, 160, 160));
        HGDIOBJ op = SelectObject(dc, dash);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, dispX_ - 1, dispY_ - 1, dispX_ + dispW_ + 1, dispY_ + dispH_ + 1);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(dash);
    }

    // 出力される範囲の外枠
    HBRUSH eb = CreateSolidBrush(RGB(48, 48, 48));
    FrameRect(dc, &outC, eb);
    DeleteObject(eb);

    // 保存される範囲の外は描かない（画面と保存結果をそろえる）
    const RECT drawable = ImageRectToClient(OutputRect());
    SaveDC(dc);
    IntersectClipRect(dc, canvas_.left, canvas_.top, canvas_.right, canvas_.bottom);
    IntersectClipRect(dc, drawable.left, drawable.top, drawable.right, drawable.bottom);
    PrepareMosaicSource();
    for (int i = 0; i < (int)annots_.size(); ++i) {
        if (i == editIndex_) continue;   // 入力欄と重ねて二重に見せない
        DrawAnnot(dc, annots_[i], scale_, dispX_, dispY_);
    }
    if (drawing_) DrawAnnot(dc, cur_, scale_, dispX_, dispY_);
    DrawFrame(dc, scale_, dispX_, dispY_);
    RestoreDC(dc, -1);

    // 消しゴムの当たり範囲・ペンの太さを円で見せる
    if (eraserOn_ && !panning_ && !rzooming_ && !drawing_) {
        const int r = std::max(3, (int)lround(CursorRadius() * scale_));
        HPEN   pn = CreatePen(PS_SOLID, 1, RGB(255, 255, 255));
        HGDIOBJ op = SelectObject(dc, pn);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Ellipse(dc, eraserPt_.x - r, eraserPt_.y - r, eraserPt_.x + r, eraserPt_.y + r);
        HPEN pn2 = CreatePen(PS_SOLID, 1, RGB(40, 40, 40));
        SelectObject(dc, pn2);
        Ellipse(dc, eraserPt_.x - r + 1, eraserPt_.y - r + 1,
                    eraserPt_.x + r - 1, eraserPt_.y + r - 1);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(pn2);
        DeleteObject(pn);
    }
}

void Editor::DrawToolbar(HDC dc)
{
    RECT rc;
    GetClientRect(hwnd_, &rc);

    RECT bar = { 0, 0, rc.right, tbH_ };
    HBRUSH bg = CreateSolidBrush(kUiBg);
    FillRect(dc, &bar, bg);
    DeleteObject(bg);

    RECT line = { 0, tbH_ - 1, rc.right, tbH_ };
    HBRUSH lb = CreateSolidBrush(kUiBorder);
    FillRect(dc, &line, lb);
    DeleteObject(lb);

    SetBkMode(dc, TRANSPARENT);

    for (const EBtn& b : btns_) {
        if (b.swatch) {
            DrawSwatch(dc, b.rc, b.color,
                       cfg_ && cfg_->penColor == b.color,
                       hover_ == b.id);
            continue;
        }
        if (b.id == E_WIDTH) {
            DrawWidthSlider(dc, b.rc, cfg_ ? cfg_->penWidth : 3,
                            cfg_ ? cfg_->penColor : RGB(255, 0, 0),
                            labelFont_, hover_ == b.id || sliderDrag_, tbLabels_);
            continue;
        }

        const bool active =
            (b.id == E_HAND  && tool_ == Tool::Hand)        ||
            (b.id == E_PEN   && tool_ == Tool::Pen)         ||
            (b.id == E_MARK  && tool_ == Tool::Highlight)   ||
            (b.id == E_ERASE && tool_ == Tool::EraseStroke) ||
            (b.id == E_DEL   && tool_ == Tool::EraseObject) ||
            (b.id == E_WIPE  && tool_ == Tool::Wipe)        ||
            (b.id == E_MOSAIC && tool_ == Tool::Mosaic)     ||
            (b.id == E_SHAPE && ShapeBtnId(tool_) != 0)     ||
            (b.id == E_TEXT  && tool_ == Tool::Text)
            || (b.id == E_BADGE && tool_ == Tool::Badge)
            || (b.id == E_OUT   && outside_)
            || (b.id == E_FRAME && frame_);

        if (active) {
            HBRUSH ab = CreateSolidBrush(kUiActive);
            FillRect(dc, &b.rc, ab);
            DeleteObject(ab);
            HBRUSH eb = CreateSolidBrush(kUiActiveEdge);
            FrameRect(dc, &b.rc, eb);
            DeleteObject(eb);
        } else if (hover_ == b.id) {
            HBRUSH hb = CreateSolidBrush(kUiHover);
            FillRect(dc, &b.rc, hb);
            DeleteObject(hb);
        }

        const int bw = (int)(b.rc.right - b.rc.left);
        const int bh = (int)(b.rc.bottom - b.rc.top);
        const int isz = std::max(12, (int)lround(ICON * tbScale_));

        Grid g;
        g.sz = isz;
        g.x  = b.rc.left + (bw - isz) / 2;
        g.y  = tbLabels_ ? (b.rc.top + 5) : (b.rc.top + (bh - isz) / 2);
        // 図形ボタンは、今選んでいる図形の絵と名前を出す
        const int iconId = (b.id == E_SHAPE) ? ShapeBtnId(shapeTool_) : b.id;
        DrawIcon(dc, iconId, g, kUiText);
        if (b.id == E_SHAPE) {
            // 右下の小さな三角: ここを押すと図形を選べる
            const int t = std::max(3, (int)lround(4 * tbScale_));
            const int cx = b.rc.right - t - 3, cy = b.rc.top + (tbLabels_ ? isz : bh / 2) ;
            POINT tri[3] = { { cx - t, cy - t / 2 }, { cx + t, cy - t / 2 }, { cx, cy + t / 2 + 1 } };
            HBRUSH tb = CreateSolidBrush(kUiSubText);
            HGDIOBJ ob = SelectObject(dc, tb);
            HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
            Polygon(dc, tri, 3);
            SelectObject(dc, op);
            SelectObject(dc, ob);
            DeleteObject(tb);
        }

        if (tbLabels_) {
            HGDIOBJ of = SelectObject(dc, labelFont_);
            SetTextColor(dc, kUiText);
            RECT tr = { b.rc.left, b.rc.top + 5 + isz + 1, b.rc.right, b.rc.bottom - 2 };
            const wchar_t* label = L"";
            for (int i = 0; i < kBtnCount; ++i)
                if (kBtnDefs[i].id == b.id) { label = kBtnDefs[i].label; break; }
            if (b.id == E_SHAPE) label = ShapeLabel(shapeTool_);
            DrawTextW(dc, label, -1, &tr, DT_CENTER | DT_SINGLELINE | DT_TOP);
            SelectObject(dc, of);
        }
    }
}

void Editor::DrawStatusBar(HDC dc)
{
    RECT rc;
    GetClientRect(hwnd_, &rc);
    if (rc.bottom - SB_H < 0) return;

    RECT bar = { 0, rc.bottom - SB_H, rc.right, rc.bottom };
    HBRUSH bg = CreateSolidBrush(kUiBg);
    FillRect(dc, &bar, bg);
    DeleteObject(bg);

    RECT line = { 0, bar.top, rc.right, bar.top + 1 };
    HBRUSH lb = CreateSolidBrush(kUiBorder);
    FillRect(dc, &line, lb);
    DeleteObject(lb);

    std::wstring text = status_;
    if (text.empty()) {
        const RECT out = OutputRect();
        const int ow = out.right - out.left;
        const int oh = out.bottom - out.top;
        wchar_t buf[240];
        const int zoom = (int)lround(scale_ * 100);
        if (ow != img_.w || oh != img_.h) {
            wsprintfW(buf, L"%d x %d px  (capture %d x %d + outside)   %d%%      "
                           L"Ctrl+wheel: zoom   Ctrl+0: fit   Ctrl+Z: undo",
                      ow, oh, img_.w, img_.h, zoom);
        } else {
            wsprintfW(buf, L"%d x %d px   %d%%      "
                           L"Ctrl+wheel: zoom   Ctrl+0: fit   Ctrl+S: save   Ctrl+Shift+S: save as",
                      img_.w, img_.h, zoom);
        }
        text = buf;
    }

    HGDIOBJ of = SelectObject(dc, uiFont_);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, kUiSubText);
    RECT tr = { 10, bar.top, rc.right - 10, rc.bottom };
    DrawTextW(dc, text.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(dc, of);
}

void Editor::SetStatus(const std::wstring& s)
{
    status_ = s;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    RECT bar = { 0, rc.bottom - SB_H, rc.right, rc.bottom };
    InvalidateRect(hwnd_, &bar, FALSE);
}

// =============================================================
//  ツールバー操作
// =============================================================

// アイコンだけの表示のときに出す名前の吹き出し。
// Windows 標準のツールチップは、この exe が comctl32 v6 のマニフェストを
// 持たないため TTTOOLINFO の大きさが合わず登録に失敗する。
// ツールバーは元々すべて自前で描いているので、吹き出しも自分で描く。
void Editor::ShowTip(int id)
{
    HideTip();

    const wchar_t* label = BtnLabel(id);
    if (!label || tbLabels_ || !hwnd_ || !uiFont_) return;

    const EBtn* hit = nullptr;
    for (const EBtn& b : btns_) if (b.id == id) { hit = &b; break; }
    if (!hit) return;

    HDC dc = GetDC(hwnd_);
    if (!dc) return;
    HGDIOBJ of = SelectObject(dc, uiFont_);
    RECT calc = { 0, 0, 0, 0 };
    DrawTextW(dc, label, -1, &calc, DT_CALCRECT | DT_SINGLELINE);
    SelectObject(dc, of);
    ReleaseDC(hwnd_, dc);

    const int w = (calc.right - calc.left) + 16;
    const int h = (calc.bottom - calc.top) + 8;

    RECT rc;
    GetClientRect(hwnd_, &rc);

    // マウスポインタの絵の下に出す。ポインタの当たり位置はツールバーの中に
    // あるので、ツールバーの下端からカーソルの高さぶん離せば必ず重ならない。
    const int clear = std::max(20, GetSystemMetrics(SM_CYCURSOR) * 3 / 4);

    RECT t;
    t.left = hit->rc.left;
    if (t.left + w > rc.right - 2) t.left = std::max(2L, rc.right - 2 - w);
    t.top    = tbH_ + clear;
    t.right  = t.left + w;
    t.bottom = t.top + h;

    tipBtn_  = id;
    tipRect_ = t;
    InvalidateRect(hwnd_, &t, FALSE);
}

void Editor::HideTip()
{
    if (hwnd_) KillTimer(hwnd_, TIMER_TIP);
    if (!tipBtn_) return;
    tipBtn_ = 0;
    RECT r = tipRect_;
    InflateRect(&r, 2, 2);
    InvalidateRect(hwnd_, &r, FALSE);   // 下にあった絵を描き直す
}

void Editor::DrawTip(HDC dc)
{
    if (!tipBtn_) return;
    const wchar_t* label = BtnLabel(tipBtn_);
    if (!label || !uiFont_) return;

    HBRUSH bg = CreateSolidBrush(RGB(56, 56, 56));
    FillRect(dc, &tipRect_, bg);
    DeleteObject(bg);

    HBRUSH ed = CreateSolidBrush(RGB(96, 96, 96));
    FrameRect(dc, &tipRect_, ed);
    DeleteObject(ed);

    HGDIOBJ of = SelectObject(dc, uiFont_);
    const int      oldBk = SetBkMode(dc, TRANSPARENT);
    const COLORREF oldFg = SetTextColor(dc, RGB(255, 255, 255));
    DrawTextW(dc, label, -1, &tipRect_, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SetTextColor(dc, oldFg);
    SetBkMode(dc, oldBk);
    SelectObject(dc, of);
}

int Editor::HitButton(POINT pt) const
{
    for (const EBtn& b : btns_)
        if (PtInRect(&b.rc, pt)) return b.id;
    return 0;
}

void Editor::OnButton(int id)
{
    switch (id) {
    case E_NEW:
        if (onNewCapture) onNewCapture(this);
        return;
    case E_HAND:  tool_ = (tool_ == Tool::Hand)        ? Tool::None : Tool::Hand;        break;
    case E_PEN:   tool_ = (tool_ == Tool::Pen)         ? Tool::None : Tool::Pen;         break;
    case E_MARK:  tool_ = (tool_ == Tool::Highlight)   ? Tool::None : Tool::Highlight;   break;
    case E_ERASE: tool_ = (tool_ == Tool::EraseStroke) ? Tool::None : Tool::EraseStroke; break;
    case E_DEL:   tool_ = (tool_ == Tool::EraseObject) ? Tool::None : Tool::EraseObject; break;
    case E_WIPE:  tool_ = (tool_ == Tool::Wipe)        ? Tool::None : Tool::Wipe;        break;
    case E_MOSAIC: tool_ = (tool_ == Tool::Mosaic)     ? Tool::None : Tool::Mosaic;      break;
    case E_ARROW:  tool_ = shapeTool_ = Tool::Arrow;   break;
    case E_BOX:    tool_ = shapeTool_ = Tool::Rect;    break;
    case E_CIRCLE: tool_ = shapeTool_ = Tool::Ellipse; break;
    case E_STAR:   tool_ = shapeTool_ = Tool::Star;    break;
    case E_TEXT:  tool_ = (tool_ == Tool::Text)        ? Tool::None : Tool::Text;        break;
    case E_BADGE: tool_ = (tool_ == Tool::Badge)       ? Tool::None : Tool::Badge;       break;
    case E_OUT:
        outside_ = !outside_;
        SetStatus(outside_ ? L"You can now draw outside the capture - the image grows"
                           : L"Drawing is limited to the captured area");
        Layout();                              // 描ける余白の分だけ表示範囲が変わる
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    case E_FRAME:
        frame_ = !frame_;
        dirty_ = true;
        InvalidateRect(hwnd_, &canvas_, FALSE);
        SyncClipboard();
        SetStatus(frame_ ? L"Frame on" : L"Frame off");
        break;
    case E_UNDO: Undo();   return;
    case E_REDO: Redo();   return;
    case E_SAVE:   DoSave();   return;
    case E_SAVEAS: DoSaveAs(); return;
    case E_COPY: DoCopy(); return;
    case E_CLOSE: PostMessageW(hwnd_, WM_CLOSE, 0, 0); return;
    case E_FIT:  ResetView(); return;
    case E_ZOOM100: {
        const POINT c = { (canvas_.left + canvas_.right) / 2,
                          (canvas_.top  + canvas_.bottom) / 2 };
        if (scale_ > 0.0) ZoomAt(c, 1.0 / scale_);
        return;
    }
    default:
        if (id >= E_SWATCH_BASE && id < E_SWATCH_BASE + kPaletteCount && cfg_) {
            cfg_->penColor = kPalette[id - E_SWATCH_BASE];
            SaveConfig(*cfg_);
            break;
        }
        return;
    }

    RECT bar = { 0, 0, 4096, tbH_ };
    InvalidateRect(hwnd_, &bar, FALSE);
}

// 図形ボタン。本体を押すと前回の図形をそのまま選び、
// 右側（三角の部分）か、すでに選んでいる状態で押すと図形の一覧を出す。
void Editor::OnShapeButton(POINT pt)
{
    const EBtn* hit = nullptr;
    for (const EBtn& b : btns_) if (b.id == E_SHAPE) { hit = &b; break; }
    if (!hit) return;

    const int w = (int)(hit->rc.right - hit->rc.left);
    const bool arrowArea = pt.x >= hit->rc.right - w * 35 / 100;
    if (!arrowArea && tool_ != shapeTool_) {
        OnButton(ShapeBtnId(shapeTool_));
        return;
    }

    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, E_ARROW,  L"Arrow");
    AppendMenuW(menu, MF_STRING, E_BOX,    L"Box");
    AppendMenuW(menu, MF_STRING, E_CIRCLE, L"Circle");
    AppendMenuW(menu, MF_STRING, E_STAR,   L"Star");
    CheckMenuRadioItem(menu, E_ARROW, E_STAR, ShapeBtnId(shapeTool_), MF_BYCOMMAND);

    POINT sp = { hit->rc.left, hit->rc.bottom };
    ClientToScreen(hwnd_, &sp);
    const int cmd = (int)TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY,
                                        sp.x, sp.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    if (cmd) OnButton(cmd);
}

// 右クリックメニュー。ツールバーと同じ項目をその場で選べるようにする。
void Editor::ShowContextMenu(POINT clientPt)
{
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    auto add = [&](int id, const wchar_t* text, bool checked = false, bool enabled = true) {
        UINT f = MF_STRING;
        if (checked) f |= MF_CHECKED;
        if (!enabled) f |= MF_GRAYED;
        AppendMenuW(menu, f, (UINT_PTR)id, text);
    };
    auto sep = [&] { AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); };

    add(E_HAND,   L"Hand",   tool_ == Tool::Hand);
    add(E_PEN,    L"Pen",    tool_ == Tool::Pen);
    add(E_MARK,   L"Marker", tool_ == Tool::Highlight);
    add(E_ARROW,  L"Arrow",  tool_ == Tool::Arrow);
    add(E_BOX,    L"Box",    tool_ == Tool::Rect);
    add(E_CIRCLE, L"Circle", tool_ == Tool::Ellipse);
    add(E_STAR,   L"Star",   tool_ == Tool::Star);
    add(E_TEXT,   L"Text",   tool_ == Tool::Text);
    add(E_BADGE,  L"Number badge", tool_ == Tool::Badge);
    sep();
    add(E_ERASE,  L"Eraser", tool_ == Tool::EraseStroke);
    add(E_DEL,    L"Delete", tool_ == Tool::EraseObject);
    add(E_WIPE,   L"Wipe image", tool_ == Tool::Wipe);
    add(E_MOSAIC, L"Mosaic", tool_ == Tool::Mosaic);
    sep();

    // 色（ツールバーの見本と同じ 8 色）
    HMENU colors = CreatePopupMenu();
    if (colors) {
        int sel = -1;
        for (int i = 0; i < kPaletteCount; ++i) {
            AppendMenuW(colors, MF_STRING, (UINT_PTR)(E_SWATCH_BASE + i), kPaletteNames[i]);
            if (cfg_ && cfg_->penColor == kPalette[i]) sel = i;
        }
        if (sel >= 0)
            CheckMenuRadioItem(colors, E_SWATCH_BASE, E_SWATCH_BASE + kPaletteCount - 1,
                               E_SWATCH_BASE + sel, MF_BYCOMMAND);
        AppendMenuW(menu, MF_POPUP, (UINT_PTR)colors, L"Color");
    }

    add(E_OUT,   L"Draw outside the capture", outside_);
    add(E_FRAME, L"Frame around the image", frame_);
    add(E_UNDO, L"Undo\tCtrl+Z", false, !history_.empty());
    add(E_REDO, L"Redo\tCtrl+Y", false, !redo_.empty());
    sep();
    add(E_ZOOM100, L"Actual size (100%)");
    add(E_FIT,     L"Fit to window\tCtrl+0");
    sep();
    add(E_NEW,    L"New capture\tCtrl+N");
    add(E_COPY,   L"Copy\tCtrl+C");
    add(E_SAVE,   L"Save\tCtrl+S");
    add(E_SAVEAS, L"Save As...\tCtrl+Shift+S");
    sep();
    add(E_CLOSE,  L"Close window\tCtrl+W");

    POINT sp = clientPt;
    ClientToScreen(hwnd_, &sp);
    SetForegroundWindow(hwnd_);   // これが無いとメニューが閉じないことがある
    const int cmd = (int)TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
                                        sp.x, sp.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);            // 下位メニューも一緒に片付く
    if (cmd) OnButton(cmd);
}

// =============================================================
//  出力
// =============================================================

bool Editor::BuildBitmap(Dib& out)
{
    if (!img_.Valid() || !imgDC_) return false;

    const RECT r = OutputRect();
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return false;
    if (!CreateDib32(w, h, out)) return false;

    HDC dc = CreateCompatibleDC(nullptr);
    HGDIOBJ old = SelectObject(dc, out.bmp);

    // 枠外に広がった部分は白で埋める
    RECT all = { 0, 0, w, h };
    HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &all, white);
    DeleteObject(white);

    // 画像座標 -> 出力座標のオフセット
    const int offX = -r.left;
    const int offY = -r.top;

    BitBlt(dc, offX, offY, img_.w, img_.h, imgDC_, 0, 0, SRCCOPY);
    PrepareMosaicSource();
    for (const Annot& an : annots_) DrawAnnot(dc, an, 1.0, offX, offY);
    DrawFrame(dc, 1.0, offX, offY);

    GdiFlush();
    SelectObject(dc, old);
    DeleteDC(dc);
    return true;
}

void Editor::SyncClipboard()
{
    if (!cfg_ || !cfg_->liveCopy) return;
    Dib tmp;
    if (!BuildBitmap(tmp)) return;
    const bool ok = CopyBitmapToClipboard(hwnd_, tmp.bmp, tmp.w, tmp.h);
    tmp.Reset();
    if (ok) SetStatus(L"Copied to clipboard - ready to paste");
}

void Editor::DoCopy()
{
    Dib tmp;
    if (!BuildBitmap(tmp)) return;
    const bool ok = CopyBitmapToClipboard(hwnd_, tmp.bmp, tmp.w, tmp.h);
    tmp.Reset();
    SetStatus(ok ? L"Copied to clipboard" : L"Failed to copy");
}

// 指定パスへ書き出す（Save と Save As の共通処理）
bool Editor::WritePng(const std::wstring& path)
{
    Dib tmp;
    if (!BuildBitmap(tmp)) {
        SetStatus(L"Save failed: could not build the image");
        return false;
    }

    HRESULT err = S_OK;
    const bool ok = SavePng(tmp.bmp, tmp.w, tmp.h, path, &err);
    tmp.Reset();

    if (ok) {
        savedPath_ = path;
        dirty_ = false;
        SetStatus(L"Saved: " + path);
        UpdateTitle();
    } else {
        wchar_t code[32];
        wsprintfW(code, L" (0x%08X)", (unsigned)err);
        SetStatus(L"Save failed: " + path + code);
    }
    return ok;
}

// 上書き保存。まだ保存していなければ日時の名前で新規保存する。
void Editor::DoSave()
{
    if (!cfg_) return;

    if (!savedPath_.empty()) {
        WritePng(savedPath_);
        return;
    }

    if (cfg_->saveDir.empty()) {
        SetStatus(L"Save failed: no output folder is configured (set it from the tray menu)");
        return;
    }
    if (!EnsureDirectory(cfg_->saveDir)) {
        SetStatus(L"Save failed: cannot create folder " + cfg_->saveDir);
        return;
    }
    WritePng(MakeTimestampPath(cfg_->saveDir));
}

// 名前をつけて保存。保存先とファイル名をダイアログで選ばせる。
void Editor::DoSaveAs()
{
    if (!cfg_) return;

    IFileSaveDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr,
                                CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg)))) {
        SetStatus(L"Save As is unavailable on this system");
        return;
    }

    const COMDLG_FILTERSPEC filter[] = { { L"PNG image", L"*.png" } };
    dlg->SetFileTypes(1, filter);
    dlg->SetDefaultExtension(L"png");
    dlg->SetTitle(L"Save screenshot as");

    // 初期のフォルダとファイル名を決める
    std::wstring dir  = cfg_->saveDir;
    std::wstring name;
    if (!savedPath_.empty()) {
        const size_t slash = savedPath_.find_last_of(L'\\');
        if (slash != std::wstring::npos) {
            dir  = savedPath_.substr(0, slash);
            name = savedPath_.substr(slash + 1);
        } else {
            name = savedPath_;
        }
    } else if (!dir.empty()) {
        const std::wstring gen = MakeTimestampPath(dir);
        const size_t slash = gen.find_last_of(L'\\');
        name = (slash == std::wstring::npos) ? gen : gen.substr(slash + 1);
    }
    if (!name.empty()) dlg->SetFileName(name.c_str());

    if (!dir.empty() && EnsureDirectory(dir)) {
        IShellItem* folder = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(dir.c_str(), nullptr, IID_PPV_ARGS(&folder))) && folder) {
            dlg->SetFolder(folder);
            folder->Release();
        }
    }

    if (SUCCEEDED(dlg->Show(hwnd_))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                WritePng(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    } else {
        SetStatus(L"Save As cancelled");
    }
    dlg->Release();
}

// ---------------------------------------------------------------- 履歴

void Editor::PushHistory()
{
    history_.push_back(annots_);
    if (history_.size() > 40) history_.erase(history_.begin());
    redo_.clear();   // 新しい操作をしたら、やり直せる先は無くなる
}

// 描いている・動かしている・入力している途中は受け付けない。
// 途中で中身を入れ替えると、操作中の番号が別の注釈を指してしまうため。
bool Editor::Busy() const
{
    return movingAnnot_ || drawing_ || erasing_ || edit_ != nullptr;
}

void Editor::Undo()
{
    if (Busy() || history_.empty()) return;
    redo_.push_back(annots_);
    annots_ = history_.back();
    history_.pop_back();
    dirty_ = true;
    Layout();                                // 表示範囲が縮むことがある
    InvalidateRect(hwnd_, nullptr, FALSE);
    SyncClipboard();
}

void Editor::Redo()
{
    if (Busy() || redo_.empty()) return;
    history_.push_back(annots_);
    annots_ = redo_.back();
    redo_.pop_back();
    dirty_ = true;
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
    SyncClipboard();
}

// 次に置く番号。今ある番号の最大値の次にするので、
// 取り消しや消しゴムで抜けが出ても自然に振り直される。
int Editor::NextBadgeNumber() const
{
    int n = 0;
    for (const Annot& a : annots_)
        if (a.tool == Tool::Badge) n = std::max(n, a.num);
    return n + 1;
}

// ---------------------------------------------------------------- 消しゴム

// 出力画像のふちに枠を描く。色と太さはパレットとスライダーに従う。
void Editor::DrawFrame(HDC dc, double scale, int offX, int offY)
{
    if (!frame_ || !cfg_) return;

    const int w = std::max(1, (int)lround(std::max(1, cfg_->penWidth) * scale));
    const RECT o = OutputRect();

    RECT r = {
        (LONG)lround(o.left   * scale) + offX,
        (LONG)lround(o.top    * scale) + offY,
        (LONG)lround(o.right  * scale) + offX,
        (LONG)lround(o.bottom * scale) + offY,
    };
    // 線は中心から左右に太るので、半分ぶん内側に寄せて画像からはみ出さないようにする
    const int in = (w + 1) / 2;
    InflateRect(&r, -in, -in);
    if (r.right <= r.left || r.bottom <= r.top) return;

    HPEN pen = CreatePen(PS_SOLID, w, cfg_->penColor);
    HGDIOBJ op = SelectObject(dc, pen);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
    Rectangle(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(pen);
}

// ペンの「消しゴム」状態に合わせてツールを切り替える。
// Windows Ink のペンは、消しゴム側（またはドライバーで割り当てた切り替えボタン）を
// 使うと PEN_FLAG_INVERTED / PEN_FLAG_ERASER が立つ。Snipping Tool と同じ挙動にする。
void Editor::SetPenEraser(bool on)
{
    if (on == penEraser_) return;
    // 描いている途中で切り替えると線が宙に浮くので、離してから反映する
    if (drawing_ || erasing_ || movingAnnot_ || panning_ || edit_) return;

    if (on) {
        // もともと Eraser を選んでいたなら、戻すときも Eraser のままにする
        penRestore_ = (tool_ != Tool::EraseStroke);
        if (penRestore_) toolBeforeEraser_ = tool_;
        tool_ = Tool::EraseStroke;
        SetStatus(L"Pen eraser");
    } else if (penRestore_ && tool_ == Tool::EraseStroke) {
        tool_ = toolBeforeEraser_;
        SetStatus(L"Pen");
    }
    HideCursorCircle();
    penEraser_ = on;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// E キー: 消しゴムと直前のツールを行き来する（ボタンにキーを割り当てた場合用）
void Editor::ToggleEraser()
{
    HideCursorCircle();
    if (drawing_ || erasing_ || movingAnnot_ || panning_) return;
    if (tool_ == Tool::EraseStroke) {
        tool_ = (toolBeforeEraser_ == Tool::EraseStroke) ? Tool::Pen : toolBeforeEraser_;
        SetStatus(L"Pen");
    } else {
        toolBeforeEraser_ = tool_;
        tool_ = Tool::EraseStroke;
        SetStatus(L"Eraser");
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

double Editor::EraserRadius() const
{
    return std::max(8.0, (cfg_ ? cfg_->penWidth : 3) * 2.0);
}

void Editor::ApplyErase(POINT ip)
{
    const double r = EraserRadius();
    bool changed = false;

    if (tool_ == Tool::EraseObject) {
        // 手前にあるものから 1 つだけ消す
        for (int i = (int)annots_.size() - 1; i >= 0; --i) {
            if (AnnotHitTest(annots_[i], ip, r)) {
                annots_.erase(annots_.begin() + i);
                changed = true;
                break;
            }
        }
    } else {
        std::vector<Annot> next;
        next.reserve(annots_.size());
        for (const Annot& a : annots_) {
            if (IsStrokeTool(a.tool)) {
                std::vector<Annot> parts = EraseFromStroke(a, ip, r);
                if (parts.size() != 1 || parts[0].pts.size() != a.pts.size()) changed = true;
                for (Annot& p : parts) next.push_back(std::move(p));
            } else {
                // 図形やテキストは形を保ったまま、当たった部分に穴を開ける
                Annot b = a;
                if (AddHole(b, ip, r)) {
                    changed = true;
                    // 消し切ったものは残さない（余白が広がったままになるため）
                    if (!AnnotErasedAway(b)) next.push_back(std::move(b));
                } else {
                    next.push_back(a);
                }
            }
        }
        if (changed) annots_.swap(next);
    }

    if (changed) {
        dirty_        = true;
        eraseChanged_ = true;
        InvalidateRect(hwnd_, &canvas_, FALSE);
    }
}

// 今届いているマウスメッセージがペンから来たものか。
// Windows はペンやタッチから作ったマウスメッセージに印を付けている。
static bool MouseFromPen()
{
    const LPARAM info = GetMessageExtraInfo();
    // 0x80 が立っているのはタッチ。ペンだけを対象にする
    return (info & 0xFFFFFF00) == 0xFF515700 && (info & 0x80) == 0;
}

// 軌跡に点を足す。筆圧・傾き付きの線なら、その時点の値も一緒に記録する。
// 値は細かく揺れるので、直前の値と混ぜてなめらかにする。
void Editor::AddStrokePoint(POINT ip)
{
    cur_.pts.push_back(ip);

    if (strokePressure_) {
        double p = std::clamp(penPressure_, 0.0, 1.0);
        // 効き方の調整（config.ini の [pen] pressureCurve）
        if (cfg_ && cfg_->pressureCurve != 1.0) p = std::pow(p, cfg_->pressureCurve);
        if (!cur_.prs.empty()) p = 0.6 * (cur_.prs.back() / 65535.0) + 0.4 * p;
        cur_.prs.push_back((WORD)lround(p * 65535.0));   // 16 ビットのまま保持
    }
    if (strokeTilt_) {
        double t = std::clamp(penTilt_, 0.0, 90.0);
        if (!cur_.tlt.empty()) t = 0.6 * cur_.tlt.back() + 0.4 * t;
        cur_.tlt.push_back((BYTE)lround(t));
    }
}

void Editor::FlattenStrokePressure()
{
    if (strokePressure_ && !cur_.prs.empty()) {
        long long sum = 0;
        for (WORD v : cur_.prs) sum += v;
        cur_.prs.assign(cur_.pts.size(), (WORD)(sum / (long long)cur_.prs.size()));
    } else {
        cur_.prs.clear();
    }
    if (strokeTilt_ && !cur_.tlt.empty()) {
        int sum = 0;
        for (BYTE v : cur_.tlt) sum += v;
        cur_.tlt.assign(cur_.pts.size(), (BYTE)(sum / (int)cur_.tlt.size()));
    } else {
        cur_.tlt.clear();
    }
}

// 描いている途中の軌跡を、始点から現在位置までの直線に置き換える
void Editor::StraightenStroke()
{
    if (!drawing_ || !IsStrokeTool(cur_.tool) || strokeStraight_) return;

    const int dx = strokeLast_.x - strokeStart_.x;
    const int dy = strokeLast_.y - strokeStart_.y;
    if (dx * dx + dy * dy < kStraightenMinPx * kStraightenMinPx) return;

    strokeStraight_ = true;
    cur_.pts.clear();
    cur_.pts.push_back(strokeStart_);
    cur_.pts.push_back(strokeLast_);
    FlattenStrokePressure();   // 直線は太さをそろえる

    KillTimer(hwnd_, TIMER_STRAIGHTEN);
    InvalidateRect(hwnd_, &canvas_, FALSE);
    SetStatus(L"Straightened - drag to adjust, release to place");
}

// モザイクの元にする画像を用意する。
// Wipe で白く消した場所は白として扱う。元の画像のまま平均すると、
// 消したはずの中身の色がモザイク越しに出てきてしまうため。
void Editor::PrepareMosaicSource()
{
    bool hasMosaic = drawing_ && cur_.tool == Tool::Mosaic;
    bool hasWipe   = false;
    for (const Annot& an : annots_) {
        if (an.tool == Tool::Mosaic) hasMosaic = true;
        if (an.tool == Tool::Wipe)   hasWipe   = true;
    }
    if (!hasMosaic || !hasWipe || !img_.bits || !imgDC_) {
        SetMosaicSource(img_.bits, img_.w, img_.h);
        return;
    }

    if (!mosaicSrc_.Valid() || mosaicSrc_.w != img_.w || mosaicSrc_.h != img_.h) {
        mosaicSrc_.Reset();
        if (!CreateDib32(img_.w, img_.h, mosaicSrc_)) {
            SetMosaicSource(nullptr, 0, 0);   // 作れなければ描かない（消した中身を出さない）
            return;
        }
    }
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) { SetMosaicSource(nullptr, 0, 0); return; }
    HGDIOBJ old = SelectObject(dc, mosaicSrc_.bmp);
    BitBlt(dc, 0, 0, img_.w, img_.h, imgDC_, 0, 0, SRCCOPY);
    for (const Annot& an : annots_)
        if (an.tool == Tool::Wipe) DrawAnnot(dc, an, 1.0, 0, 0);
    GdiFlush();
    SelectObject(dc, old);
    DeleteDC(dc);
    SetMosaicSource(mosaicSrc_.bits, mosaicSrc_.w, mosaicSrc_.h);
}

// 動かし終わったときの確定処理。
// 離したとき（allowEdit = true）と、つかみが外れたときの両方から呼ぶ。
void Editor::FinishMove(bool allowEdit)
{
    movingAnnot_ = false;
    if (GetCapture() == hwnd_) ReleaseCapture();   // 中で WM_CAPTURECHANGED が来ても、もう何もしない

    if (moveMoved_) {
        dirty_ = true;
        Layout();                    // 動かした先に合わせて表示範囲を直す
        InvalidateRect(hwnd_, nullptr, FALSE);
        SyncClipboard();
    } else if (allowEdit && moveIndex_ >= 0 && moveIndex_ < (int)annots_.size() &&
               annots_[moveIndex_].tool == Tool::Text) {
        BeginTextEdit(moveIndex_);   // 文字は、動かさずに離したら中身を直す
    }
}

void Editor::HideCursorCircle()
{
    if (!eraserOn_) return;
    InvalidateEraserCursor();
    eraserOn_ = false;
}

// カーソルに出す円の半径（画像座標）。消しゴムは消える範囲、ペンは線の太さ。
double Editor::CursorRadius() const
{
    if (IsEraser(tool_)) return EraserRadius();
    if (IsStrokeTool(tool_) && cfg_) return std::max(1.0, EffectiveWidth(cfg_->penWidth, tool_) / 2.0);
    return 0.0;
}

void Editor::InvalidateEraserCursor()
{
    if (!eraserOn_) return;
    const int r = std::max(3, (int)lround(CursorRadius() * scale_)) + 3;
    RECT c = { eraserPt_.x - r, eraserPt_.y - r, eraserPt_.x + r, eraserPt_.y + r };
    InvalidateRect(hwnd_, &c, FALSE);
}

// ---------------------------------------------------------------- 拡大縮小

void Editor::ZoomAt(POINT c, double factor)
{
    if (!img_.Valid() || scale_ <= 0.0) return;

    const double oldScale = scale_;
    const double ns = std::clamp(oldScale * factor, 0.05, 8.0);
    if (ns == oldScale) return;

    // カーソルの下にある画像の位置（画像座標）を控える
    const double ix = (c.x - dispX_) / oldScale;
    const double iy = (c.y - dispY_) / oldScale;

    scale_ = ns;
    Layout();   // 新しい倍率で contentW_/H_ を出す

    // その点がカーソル位置に来るようスクロール量を決める
    const RECT cr = ContentRect();
    const double wantContentX = c.x - (ix - cr.left) * ns;
    const double wantContentY = c.y - (iy - cr.top)  * ns;
    SetScroll((int)lround(canvas_.left - wantContentX),
              (int)lround(canvas_.top  - wantContentY));

    Layout();
    wchar_t buf[80];
    wsprintfW(buf, L"Zoom %d%%    (Ctrl+0: fit to window)", (int)lround(ns * 100));
    SetStatus(buf);
    InvalidateRect(hwnd_, &canvas_, FALSE);
}

void Editor::ResetView()
{
    scaleReady_ = false;   // 次の Layout でウィンドウに合わせ直す
    scrollX_ = scrollY_ = 0;
    Layout();
    status_.clear();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// =============================================================
//  テキスト入力
// =============================================================

// 入力欄を出す共通処理。新規も編集も同じ箱を使う。
void Editor::OpenTextBox(POINT clientPt, int sizePx, const wchar_t* initial)
{
    editClientPt_ = clientPt;
    const int h = std::max(18, (int)lround(sizePx * scale_)) + 12;
    int w = (int)(ImageRectToClient(SheetRect()).right - clientPt.x);
    w = std::clamp(w, 140, 420);

    edit_ = CreateWindowExW(0, L"EDIT", L"",
                            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
                            clientPt.x, clientPt.y, w, h, hwnd_, (HMENU)(UINT_PTR)100,
                            inst_, nullptr);
    if (!edit_) return;

    if (editFont_) DeleteObject(editFont_);
    const int fh = std::max(10, (int)lround(sizePx * scale_));
    editFont_ = MakeAnnotFont(fh);
    SendMessageW(edit_, WM_SETFONT, (WPARAM)editFont_, TRUE);
    SetWindowSubclass(edit_, EditProc, 1, (DWORD_PTR)this);

    if (initial && *initial) {
        SetWindowTextW(edit_, initial);
        SendMessageW(edit_, EM_SETSEL, 0, -1);   // すぐ打ち直せるよう全選択
    }
    SetFocus(edit_);
}

void Editor::BeginText(POINT clientPt)
{
    CancelText();
    OpenTextBox(clientPt, cfg_->textSize, nullptr);
    editIndex_ = -1;
    SetStatus(L"Type the text, then press Enter");
}

// すでに置いたテキストを直す。文字が元の位置に重なるよう、枠の分だけ戻す。
void Editor::BeginTextEdit(int index)
{
    if (index < 0 || index >= (int)annots_.size()) return;
    if (annots_[index].tool != Tool::Text) return;

    CancelText();
    const Annot& an = annots_[index];
    POINT c = ImageToClient(an.a);
    c.x -= 3;
    c.y -= 3;

    OpenTextBox(c, an.size, an.text.c_str());
    if (!edit_) return;
    editIndex_ = index;
    InvalidateRect(hwnd_, &canvas_, FALSE);   // 元の文字は隠して二重に見せない
    SetStatus(L"Edit the text, then press Enter (empty deletes it)");
}

// 手のひらでつかめる注釈（手前から探す）。
// Wipe は画像の一部として扱うのでつかまない（白い帯が動いてしまうため）。
int Editor::GrabHitIndex(POINT clientPt) const
{
    if (!PtInRect(&canvas_, clientPt)) return -1;
    const POINT ip = ClientToImageRaw(clientPt);
    for (int i = (int)annots_.size() - 1; i >= 0; --i) {
        const Tool t = annots_[i].tool;
        const bool grabbable = t == Tool::Text || t == Tool::Badge || t == Tool::Arrow ||
                               t == Tool::Rect || t == Tool::Ellipse || t == Tool::Star;
        // モザイクはつかまない。スクロールのつもりでずらすと、隠した中身が見えてしまう
        if (grabbable && AnnotHitTest(annots_[i], ip, 3.0)) return i;
    }
    return -1;
}

int Editor::TextHitIndex(POINT clientPt) const
{
    if (!PtInRect(&canvas_, clientPt)) return -1;
    const POINT ip = ClientToImageRaw(clientPt);
    for (int i = (int)annots_.size() - 1; i >= 0; --i)
        if (annots_[i].tool == Tool::Text && AnnotHitTest(annots_[i], ip, 2.0)) return i;
    return -1;
}

void Editor::CommitText()
{
    if (!edit_) return;

    wchar_t buf[512] = {};
    GetWindowTextW(edit_, buf, 512);

    RemoveWindowSubclass(edit_, EditProc, 1);
    DestroyWindow(edit_);
    edit_ = nullptr;

    const int idx = editIndex_;
    editIndex_ = -1;
    bool changed = false;

    if (idx >= 0 && idx < (int)annots_.size()) {
        // 既存のテキストを直した
        if (annots_[idx].text != buf) {
            PushHistory();
            if (buf[0]) {
                annots_[idx].text = buf;
                MeasureAnnotText(annots_[idx]);
            } else {
                annots_.erase(annots_.begin() + idx);   // 空にしたら消す
            }
            changed = true;
        }
    } else if (buf[0]) {
        PushHistory();
        Annot an;
        an.tool  = Tool::Text;
        an.grow  = outside_;   // オフで置いた文字は画像を広げない
        an.a     = ClientToImage({ editClientPt_.x + 3, editClientPt_.y + 3 });
        an.b     = an.a;
        an.color = cfg_->penColor;
        an.width = cfg_->penWidth;
        an.size  = cfg_->textSize;
        an.text  = buf;
        MeasureAnnotText(an);      // 出力範囲を正確に出すため実寸を測っておく
        annots_.push_back(an);
        changed = true;
    }

    if (changed) {
        dirty_ = true;
        Layout();                                // 文字の分だけ表示範囲が変わる
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
    SetFocus(hwnd_);
    if (changed) SyncClipboard();
}

void Editor::CancelText()
{
    if (!edit_) return;
    RemoveWindowSubclass(edit_, EditProc, 1);
    DestroyWindow(edit_);
    edit_ = nullptr;
    editIndex_ = -1;
    if (hwnd_) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        SetFocus(hwnd_);
    }
}

LRESULT CALLBACK Editor::EditProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                  UINT_PTR id, DWORD_PTR)
{
    switch (msg) {
    case WM_KEYDOWN:
        if (wp == VK_RETURN) { PostMessageW(GetParent(hwnd), WM_APP_TEXT_COMMIT, 0, 0); return 0; }
        if (wp == VK_ESCAPE) { PostMessageW(GetParent(hwnd), WM_APP_TEXT_CANCEL, 0, 0); return 0; }
        break;
    case WM_CHAR:
        if (wp == VK_RETURN || wp == VK_ESCAPE) return 0;
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, EditProc, id);
        break;
    default:
        break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// =============================================================
//  メッセージ処理
// =============================================================

LRESULT Editor::WndProc(UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
        OnPaint();
        return 0;

    case WM_SIZE:
        Layout();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO* mmi = (MINMAXINFO*)lp;
        RECT r = { 0, 0, ToolbarMinWidth(), 260 };
        AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
        mmi->ptMinTrackSize.x = r.right - r.left;
        mmi->ptMinTrackSize.y = r.bottom - r.top;
        return 0;
    }

    // ペン入力。ここで消しゴム状態だけ読み取り、処理自体は既定に任せる
    // （DefWindowProc がいつものマウスメッセージに変換して送ってくれる）。
    case WM_POINTERLEAVE: {
        // ペンを画面から離したら、消しゴムに切り替えていた状態を戻す
        POINTER_INPUT_TYPE type = PT_POINTER;
        if (GetPointerType(GET_POINTERID_WPARAM(wp), &type) && type == PT_PEN)
            SetPenEraser(false);
        break;
    }

    case WM_POINTERENTER:
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE: {
        const UINT32 id = GET_POINTERID_WPARAM(wp);
        POINTER_INPUT_TYPE type = PT_POINTER;
        if (GetPointerType(id, &type) && type == PT_PEN) {
            POINTER_PEN_INFO pi = {};
            if (GetPointerPenInfo(id, &pi)) {
                SetPenEraser((pi.penFlags & (PEN_FLAG_INVERTED | PEN_FLAG_ERASER)) != 0);
                // 筆圧は 0〜1024。対応していないペンでは -1 のままにする
                penPressure_ = (pi.penMask & PEN_MASK_PRESSURE) ? pi.pressure / 1024.0 : -1.0;
                // 傾きは X・Y 方向それぞれ -90〜90 度。寝かせた角度の大きさだけを使う
                if (pi.penMask & (PEN_MASK_TILT_X | PEN_MASK_TILT_Y)) {
                    const double tx = (pi.penMask & PEN_MASK_TILT_X) ? pi.tiltX : 0;
                    const double ty = (pi.penMask & PEN_MASK_TILT_Y) ? pi.tiltY : 0;
                    penTilt_ = std::min(90.0, std::sqrt(tx * tx + ty * ty));
                } else {
                    penTilt_ = -1.0;
                }
            }
        }
        break;
    }

    case WM_APP_TEXT_COMMIT: CommitText(); return 0;
    case WM_APP_TEXT_CANCEL: CancelText(); return 0;

    case WM_SETCURSOR:
        // 枠の上（HTLEFT/HTBOTTOMRIGHT など）はシステムに任せる。
        // ここを奪うとリサイズカーソルが出ず、掴めないように見える。
        if ((HWND)wp != hwnd_ || LOWORD(lp) != HTCLIENT) break;
        {
            // 手のひらツールのときだけ、画像の上で掴めることを示す
            POINT p;
            GetCursorPos(&p);
            ScreenToClient(hwnd_, &p);
            const bool hand = curHand_ &&
                              (panning_ || (tool_ == Tool::Hand && PtInRect(&canvas_, p)));
            SetCursor(hand ? curHand_ : curArrow_);
        }
        return TRUE;

    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (edit_) { CommitText(); return 0; }

        HideTip();
        const int id = HitButton(pt);
        if (id == E_WIDTH) {
            sliderDrag_ = true;
            SetCapture(hwnd_);
            SetPenWidthFromX(pt.x);
            return 0;
        }
        if (id == E_SHAPE) { OnShapeButton(pt); return 0; }
        if (id) { OnButton(id); return 0; }

        // 手のひら: テキストの上ならそれをつかむ。何も無ければ表示位置を動かす。
        if (tool_ == Tool::Hand && PtInRect(&canvas_, pt)) {
            const int ti = GrabHitIndex(pt);
            if (ti >= 0) {
                movingAnnot_ = true;
                moveMoved_  = false;
                moveIndex_  = ti;
                moveStart_  = ClientToImageRaw(pt);
                moveOrig_   = annots_[ti];
                SetCapture(hwnd_);
                SetStatus(annots_[ti].tool == Tool::Text
                          ? L"Drag to move - release without moving to edit"
                          : L"Drag to move");
                return 0;
            }
            panning_  = true;
            panStart_ = pt;
            panBaseX_ = scrollX_;
            panBaseY_ = scrollY_;
            SetCapture(hwnd_);
            return 0;
        }

        // 消しゴム
        if (IsEraser(tool_) && InSheet(pt)) {
            PushHistory();
            erasing_      = true;
            eraseChanged_ = false;
            SetCapture(hwnd_);
            ApplyErase(ClientToImage(pt));
            return 0;
        }

        // 番号バッジは押した場所に置くだけ
        if (tool_ == Tool::Badge && InSheet(pt) && cfg_) {
            PushHistory();
            Annot an;
            an.tool  = Tool::Badge;
            an.grow  = outside_;
            an.a     = ClientToImage(pt);
            an.b     = an.a;
            an.color = cfg_->penColor;
            an.width = cfg_->penWidth;
            an.num   = NextBadgeNumber();
            annots_.push_back(an);
            dirty_ = true;
            Layout();                       // 枠外に置いた分だけ広がる
            InvalidateRect(hwnd_, nullptr, FALSE);
            SyncClipboard();
            return 0;
        }

        // 画像の外側の余白にも描ける
        if (tool_ != Tool::None && InSheet(pt)) {
            if (tool_ == Tool::Text) {
                // 置いてある文字の上なら、新しく作らずにそれを直す
                const int ti = TextHitIndex(pt);
                if (ti >= 0) BeginTextEdit(ti);
                else         BeginText(pt);
                return 0;
            }
            PushHistory();
            cur_ = Annot{};
            cur_.tool  = tool_;
            cur_.grow  = outside_;
            // 消しゴムはパレットの色ではなく、常に画像の外と同じ白で塗る
            cur_.color = (tool_ == Tool::Wipe) ? kWipeColor : cfg_->penColor;
            cur_.width = cfg_->penWidth;
            cur_.size  = cfg_->textSize;
            const POINT ip = ClientToImage(pt);
            cur_.a = ip;
            cur_.b = ip;
            if (IsStrokeTool(tool_)) {
                if (eraserOn_) { InvalidateEraserCursor(); eraserOn_ = false; }   // 描く間は円を消す
                // ペンで描いたときだけ筆圧を使う（マウスでは一定の太さ）
                const bool pen  = (tool_ == Tool::Pen) && MouseFromPen();
                strokePressure_ = pen && penPressure_ >= 0.0;
                strokeTilt_     = pen && penTilt_ >= 0.0;
                AddStrokePoint(ip);
                // 長押しで直線に補正するための計測を始める
                strokeStraight_ = false;
                strokeStart_    = ip;
                strokeLast_     = ip;
                SetTimer(hwnd_, TIMER_STRAIGHTEN, kStraightenMs, nullptr);
            }
            drawing_ = true;
            SetCapture(hwnd_);
        }
        return 0;
    }

    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };

        // これを出しておかないと WM_MOUSELEAVE が届かず、
        // ウィンドウ外へ出てもボタンが光ったままになる
        if (!tracking_) {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd_, 0 };
            tracking_ = TrackMouseEvent(&tme) != FALSE;
        }

        if (sliderDrag_) {
            SetPenWidthFromX(pt.x);
            return 0;
        }

        if (movingAnnot_) {
            if (moveIndex_ < 0 || moveIndex_ >= (int)annots_.size()) {
                movingAnnot_ = false;
                if (GetCapture() == hwnd_) ReleaseCapture();
                return 0;
            }
            const POINT ip = ClientToImageRaw(pt);
            const int dx = ip.x - moveStart_.x, dy = ip.y - moveStart_.y;
            if (!moveMoved_) {
                if (dx * dx + dy * dy < 9) return 0;   // 手ぶれで動かさない
                PushHistory();                         // 動かす直前に控える
                moveMoved_ = true;
            }
            // 描ける範囲からはみ出さない量に抑える
            const RECT d = DrawableRect(moveIndex_);
            const RECT e = AnnotExtent(moveOrig_);
            const LONG loX = d.left - e.left, hiX = std::max(loX, d.right  - e.right);
            const LONG loY = d.top  - e.top,  hiY = std::max(loY, d.bottom - e.bottom);
            const LONG mx = std::clamp((LONG)dx, loX, hiX);
            const LONG my = std::clamp((LONG)dy, loY, hiY);

            // つかんだ時点の形から、位置だけずらす（消し跡の穴も一緒に）
            Annot an = moveOrig_;
            an.a.x += mx; an.a.y += my;
            an.b.x += mx; an.b.y += my;
            for (POINT& q : an.pts) { q.x += mx; q.y += my; }
            for (Hole& h : an.holes) { h.c.x += mx; h.c.y += my; }
            an.grow = outside_;   // 動かした先で広げてよいかは今の設定に従う
            annots_[moveIndex_] = std::move(an);
            InvalidateRect(hwnd_, &canvas_, FALSE);
            return 0;
        }

        if (panning_) {
            SetScroll(panBaseX_ - (pt.x - panStart_.x),
                      panBaseY_ - (pt.y - panStart_.y));
            return 0;
        }

        // 右ボタンドラッグ: 右へ動かすほど拡大、左へ動かすほど縮小。
        // 押した位置を基準にするので、そこにある部分は動かない。
        if (rzooming_) {
            // 少し動かすまでは何もしない。動かなければ離した時にメニューを出す。
            if (!rzoomMoved_) {
                if (std::abs(pt.x - rzoomStart_.x) < 5) return 0;
                rzoomMoved_ = true;
            }
            const double want = std::clamp(
                rzoomBase_ * std::pow(kRZoomPerPx, (double)(pt.x - rzoomStart_.x)),
                0.05, 8.0);
            if (scale_ > 0.0 && want != scale_) ZoomAt(rzoomStart_, want / scale_);
            return 0;
        }

        // 消しゴムの当たり範囲を円で見せる。
        // ツールバーの上ではここで止めず、下のボタン反応まで進める。
        if (IsEraser(tool_) && (erasing_ || PtInRect(&canvas_, pt))) {
            InvalidateEraserCursor();
            eraserOn_ = InSheet(pt);
            eraserPt_ = pt;
            InvalidateEraserCursor();
            if (erasing_) ApplyErase(ClientToImage(pt));
            return 0;
        }
        if (eraserOn_) { InvalidateEraserCursor(); eraserOn_ = false; }

        // ペン・蛍光ペン・Wipe は、描く前に太さを円で見せる
        if (!drawing_ && IsStrokeTool(tool_) && PtInRect(&canvas_, pt)) {
            eraserPt_ = pt;
            eraserOn_ = InSheet(pt);
            InvalidateEraserCursor();
        }

        if (drawing_) {
            const POINT ip = ClientToImage(pt);

            // 画像の外にはみ出したら白地が広がるので、キャンバス全体を描き直す
            const RECT e = AnnotExtent(cur_);
            const bool outside = (e.left < 0 || e.top < 0 ||
                                  e.right > img_.w || e.bottom > img_.h);

            if (IsStrokeTool(cur_.tool)) {
                // 直線に補正済みなら終点だけを動かす
                if (strokeStraight_) {
                    strokeLast_ = ip;
                    cur_.pts.clear();
                    cur_.pts.push_back(strokeStart_);
                    cur_.pts.push_back(ip);
                    if (!cur_.prs.empty()) cur_.prs.assign(2, cur_.prs.front());
                    if (!cur_.tlt.empty()) cur_.tlt.assign(2, cur_.tlt.front());
                    InvalidateRect(hwnd_, &canvas_, FALSE);
                    return 0;
                }

                const POINT last = cur_.pts.empty() ? ip : cur_.pts.back();
                const int dx = ip.x - last.x, dy = ip.y - last.y;
                if (dx * dx + dy * dy >= 2) {
                    strokeLast_ = ip;
                    // 動いたので「静止」の計測をやり直す
                    SetTimer(hwnd_, TIMER_STRAIGHTEN, kStraightenMs, nullptr);
                    AddStrokePoint(ip);
                    if (outside) {
                        InvalidateRect(hwnd_, &canvas_, FALSE);
                    } else {
                        POINT c1 = ImageToClient(last);
                        POINT c2 = ImageToClient(ip);
                        RECT r = { std::min(c1.x, c2.x), std::min(c1.y, c2.y),
                                   std::max(c1.x, c2.x), std::max(c1.y, c2.y) };
                        const int m = (int)lround(MaxStrokeWidth(cur_) * scale_) + 8;   // 筆圧で太くなる分も含める
                        InflateRect(&r, m, m);
                        InvalidateRect(hwnd_, &r, FALSE);
                    }
                }
            } else {
                RECT oldB = AnnotBounds(cur_);
                cur_.b = ip;
                RECT newB = AnnotBounds(cur_);
                if (outside) {
                    InvalidateRect(hwnd_, &canvas_, FALSE);
                } else {
                    RECT u;
                    UnionRect(&u, &oldB, &newB);
                    InvalidateImageRect(u);
                }
            }
            return 0;
        }

        const int id = HitButton(pt);
        if (id != hover_) {
            hover_ = id;
            RECT bar = { 0, 0, 4096, tbH_ };
            InvalidateRect(hwnd_, &bar, FALSE);

            // ラベルが省かれているときだけ、少し待ってから名前を出す
            HideTip();
            if (!tbLabels_ && BtnLabel(id)) SetTimer(hwnd_, TIMER_TIP, kTipDelayMs, nullptr);
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        if (movingAnnot_) {
            FinishMove(true);
            return 0;
        }
        if (panning_) {          // 手のひらツールでの移動を終える
            panning_ = false;
            if (GetCapture() == hwnd_) ReleaseCapture();
            return 0;
        }
        if (sliderDrag_) {
            sliderDrag_ = false;
            if (GetCapture() == hwnd_) ReleaseCapture();
            if (cfg_) SaveConfig(*cfg_);   // 確定してから書き出す
            InvalidateRect(hwnd_, &sliderCell_, FALSE);
            return 0;
        }
        if (erasing_) {
            erasing_ = false;
            if (GetCapture() == hwnd_) ReleaseCapture();
            if (eraseChanged_) {
                Layout();                    // 消した分だけ表示範囲が縮む
                InvalidateRect(hwnd_, nullptr, FALSE);
                SyncClipboard();
            } else if (!history_.empty()) {
                history_.pop_back();   // 何も消えなかったので履歴も戻す
            }
            return 0;
        }
        if (!drawing_) return 0;
        if (GetCapture() == hwnd_) ReleaseCapture();
        KillTimer(hwnd_, TIMER_STRAIGHTEN);
        drawing_ = false;
        strokeStraight_ = false;

        bool added = false;
        if (IsStrokeTool(cur_.tool)) {
            added = !cur_.pts.empty();
        } else {
            const int dx = cur_.b.x - cur_.a.x;
            const int dy = cur_.b.y - cur_.a.y;
            added = (dx * dx + dy * dy >= 9);
        }

        if (added) {
            annots_.push_back(cur_);
            dirty_ = true;
        } else if (!history_.empty()) {
            history_.pop_back();   // 何も足さなかったので履歴も戻す
        }
        cur_ = Annot{};
        Layout();                                // 描いた分だけ表示範囲を広げる
        InvalidateRect(hwnd_, nullptr, FALSE);

        if (added) SyncClipboard();
        return 0;
    }

    case WM_TIMER:
        if (wp == TIMER_STRAIGHTEN) {
            KillTimer(hwnd_, TIMER_STRAIGHTEN);
            StraightenStroke();   // 一定時間動かなければ直線にする
        } else if (wp == TIMER_TIP) {
            KillTimer(hwnd_, TIMER_TIP);
            ShowTip(hover_);
        }
        return 0;

    case WM_MOUSELEAVE: {
        tracking_ = false;
        HideTip();
        if (eraserOn_) { InvalidateEraserCursor(); eraserOn_ = false; }
        if (hover_ != 0) {
            hover_ = 0;
            RECT bar = { 0, 0, 4096, tbH_ };
            InvalidateRect(hwnd_, &bar, FALSE);
        }
        return 0;
    }

    // Ctrl+ホイール: 拡大縮小 / ホイール: 縦スクロール / Shift+ホイール: 横スクロール
    case WM_MOUSEWHEEL: {
        const int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (delta == 0) return 0;

        if (GetKeyState(VK_CONTROL) & 0x8000) {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd_, &pt);         // ホイールは画面座標で来る
            ZoomAt(pt, delta > 0 ? 1.15 : (1.0 / 1.15));
            return 0;
        }

        const int step = 60 * delta / WHEEL_DELTA;
        if (GetKeyState(VK_SHIFT) & 0x8000) SetScroll(scrollX_ - step, scrollY_);
        else                                SetScroll(scrollX_, scrollY_ - step);
        return 0;
    }

    case WM_HSCROLL:
    case WM_VSCROLL: {
        const bool horz = (msg == WM_HSCROLL);
        const int  cw   = (int)(canvas_.right - canvas_.left);
        const int  ch   = (int)(canvas_.bottom - canvas_.top);
        const int  page = horz ? cw : ch;
        int pos = horz ? scrollX_ : scrollY_;

        SCROLLINFO si = {};
        si.cbSize = sizeof(si);
        si.fMask  = SIF_TRACKPOS;
        GetScrollInfo(hwnd_, horz ? SB_HORZ : SB_VERT, &si);

        switch (LOWORD(wp)) {
        case SB_LINELEFT:  pos -= 40;            break;   // SB_LINEUP と同値
        case SB_LINERIGHT: pos += 40;            break;   // SB_LINEDOWN と同値
        case SB_PAGELEFT:  pos -= page;          break;
        case SB_PAGERIGHT: pos += page;          break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: pos = si.nTrackPos; break;
        default: return 0;
        }
        if (horz) SetScroll(pos, scrollY_);
        else      SetScroll(scrollX_, pos);
        return 0;
    }

    // 中ボタンドラッグで表示位置を動かす
    case WM_MBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        if (!PtInRect(&canvas_, pt)) return 0;
        panning_   = true;
        panStart_  = pt;
        panBaseX_  = scrollX_;
        panBaseY_  = scrollY_;
        SetCapture(hwnd_);
        return 0;
    }

    case WM_MBUTTONUP:
        if (panning_) {
            panning_ = false;
            if (GetCapture() == hwnd_) ReleaseCapture();
        }
        return 0;

    // 右ボタン: 横にドラッグで拡大縮小、動かさずに離せばメニュー
    case WM_RBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        HideTip();
        if (edit_) CommitText();
        rzoomStart_ = pt;
        rzoomMoved_ = false;
        if (PtInRect(&canvas_, pt) && img_.Valid() && scale_ > 0.0) {
            if (eraserOn_) { InvalidateEraserCursor(); eraserOn_ = false; }
            rzooming_  = true;
            rzoomBase_ = scale_;
            SetCapture(hwnd_);
        }
        return 0;
    }

    case WM_RBUTTONUP: {
        const bool zoomed = rzooming_ && rzoomMoved_;
        if (rzooming_) {
            rzooming_ = false;
            if (GetCapture() == hwnd_) ReleaseCapture();
        }
        if (!zoomed) {
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ShowContextMenu(pt);
        }
        return 0;
    }

    // 取り消し（Alt+Tab など）で掴んだままにならないようにする
    case WM_CAPTURECHANGED:
        if ((HWND)lp != hwnd_) {
            rzooming_   = false;
            panning_    = false;
            if (movingAnnot_) FinishMove(false);   // 動かした分は確定させる（編集には入らない）
        }
        return 0;

    case WM_KEYDOWN: {
        const bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT)   & 0x8000) != 0;
        switch (wp) {
        case 'Z':
            if (ctrl && shift) Redo();   // Ctrl+Shift+Z でも進める
            else if (ctrl)     Undo();
            return 0;
        case 'Y': if (ctrl) Redo();   return 0;
        case 'C': if (ctrl) DoCopy(); return 0;
        case 'S':
            if (ctrl && shift) DoSaveAs();   // Ctrl+Shift+S: 名前をつけて保存
            else if (ctrl)     DoSave();     // Ctrl+S: 上書き保存
            return 0;
        case 'N': if (ctrl && onNewCapture) onNewCapture(this); return 0;
        case 'W':
            // Ctrl+W: このウィンドウを閉じる（自動保存は WM_CLOSE 側で行う）
            if (ctrl) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            return 0;
        case '0': if (ctrl) ResetView(); return 0;
        case 'E':
            if (!ctrl && !(lp & 0x40000000)) ToggleEraser();   // 押しっぱなしの繰り返しは無視
            return 0;
        case VK_ESCAPE:
            HideCursorCircle();
            if (tool_ != Tool::None) {
                tool_ = Tool::None;
                RECT bar = { 0, 0, 4096, tbH_ };
                InvalidateRect(hwnd_, &bar, FALSE);
            } else {
                PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            }
            return 0;
        default:
            return 0;
        }
    }

    case WM_CLOSE:
        CancelText();
        // 閉じる前に未保存の変更を書き出す
        if (dirty_ && cfg_ && cfg_->autoSave) {
            DoSave();
            if (!savedPath_.empty() && onAutoSaved) onAutoSaved(savedPath_);
        }
        DestroyWindow(hwnd_);
        return 0;

    case WM_DESTROY:
        edit_ = nullptr;   // 子ウィンドウは一緒に破棄される
        return 0;

    case WM_NCDESTROY:
        hwnd_ = nullptr;
        if (onClosed) onClosed(this);   // 呼び出し側にインスタンスの後片付けを任せる
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
