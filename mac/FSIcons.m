#import "FSIcons.h"

// ---------------------------------------------------------------- 配色

// ライトは Windows 版と同じ値、ダークは同じ役割で読み替えたもの
static NSColor *Dyn(int lr, int lg, int lb, int dr, int dg, int db)
{
    return [NSColor colorWithName:nil dynamicProvider:^NSColor *(NSAppearance *ap) {
        NSAppearanceName name = [ap bestMatchFromAppearancesWithNames:@[
            NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]];
        const BOOL dark = [name isEqualToString:NSAppearanceNameDarkAqua];
        return dark ? FSRGB(dr, dg, db) : FSRGB(lr, lg, lb);
    }];
}

NSColor *FSUiBg(void)         { static NSColor *c; if (!c) c = Dyn(243,243,243,  44, 44, 46); return c; }
NSColor *FSUiBorder(void)     { static NSColor *c; if (!c) c = Dyn(219,219,219,  64, 64, 66); return c; }
NSColor *FSUiText(void)       { static NSColor *c; if (!c) c = Dyn( 28, 28, 28, 235,235,235); return c; }
NSColor *FSUiSubText(void)    { static NSColor *c; if (!c) c = Dyn( 96, 96, 96, 160,160,160); return c; }
NSColor *FSUiHover(void)      { static NSColor *c; if (!c) c = Dyn(230,230,230,  62, 62, 64); return c; }
NSColor *FSUiActive(void)     { static NSColor *c; if (!c) c = Dyn(205,229,249,  10, 70,120); return c; }
NSColor *FSUiActiveEdge(void) { static NSColor *c; if (!c) c = Dyn(  0,120,215,  10,132,255); return c; }
NSColor *FSCanvasBg(void)     { static NSColor *c; if (!c) c = Dyn( 94, 94, 94,  38, 38, 40); return c; }

// ---------------------------------------------------------------- パレット

// 常時表示する 8 色（Windows 版と同じ並び）
static const FSColor kPalette[] = {
    {230,  50,  50},   // 赤
    {255, 140,   0},   // オレンジ
    {255, 205,   0},   // 黄
    { 30, 180,  90},   // 緑
    {  0, 120, 215},   // 青
    {150,  60, 200},   // 紫
    {255, 255, 255},   // 白
    { 25,  25,  25},   // 黒
};
const int FSPaletteCount = (int)(sizeof(kPalette) / sizeof(kPalette[0]));

static NSString *const kPaletteNames[] = {
    @"Red", @"Orange", @"Yellow", @"Green", @"Blue", @"Purple", @"White", @"Black",
};

FSColor FSPaletteColor(int index)
{
    if (index < 0 || index >= FSPaletteCount) return kPalette[0];
    return kPalette[index];
}

NSString *FSPaletteName(int index)
{
    if (index < 0 || index >= FSPaletteCount) return @"";
    return kPaletteNames[index];
}

// ---------------------------------------------------------------- ボタン名

typedef struct { NSInteger id; __unsafe_unretained NSString *label; } FSBtnDef;
static const FSBtnDef kBtnDefs[] = {
    { FSBtnNew,    @"New"     },
    { FSBtnHand,   @"Hand"    },
    { FSBtnPen,    @"Pen"     },
    { FSBtnMark,   @"Marker"  },
    { FSBtnErase,  @"Eraser"  },
    { FSBtnDel,    @"Delete"  },
    { FSBtnWipe,   @"Wipe"    },
    { FSBtnArrow,  @"Arrow"   },
    { FSBtnBox,    @"Box"     },
    { FSBtnCircle, @"Circle"  },
    { FSBtnStar,   @"Star"    },
    { FSBtnText,   @"Text"    },
    { FSBtnBadge,  @"Number"  },
    { FSBtnFrame,  @"Frame"   },
    { FSBtnUndo,   @"Undo"    },
    { FSBtnRedo,   @"Redo"    },
    { FSBtnSave,   @"Save"    },
    { FSBtnSaveAs, @"Save As" },
    { FSBtnCopy,   @"Copy"    },
};
static const int kBtnCount = (int)(sizeof(kBtnDefs) / sizeof(kBtnDefs[0]));

NSString *FSBtnLabel(NSInteger btnId)
{
    for (int i = 0; i < kBtnCount; ++i)
        if (kBtnDefs[i].id == btnId) return kBtnDefs[i].label;
    return nil;
}

// ---------------------------------------------------------------- 24 単位のグリッド

typedef struct { CGFloat x, y, sz; } Grid;

static inline CGFloat GU(Grid g, CGFloat u) { return u * g.sz / 24.0; }
static inline CGFloat GX(Grid g, CGFloat u) { return g.x + GU(g, u); }
static inline CGFloat GY(Grid g, CGFloat u) { return g.y + GU(g, u); }
static inline CGFloat GW(Grid g, CGFloat u) { return MAX(1.0, GU(g, u)); }

static void GLine(Grid g, CGFloat x1, CGFloat y1, CGFloat x2, CGFloat y2, CGFloat w, NSColor *c)
{
    NSBezierPath *p = [NSBezierPath bezierPath];
    p.lineWidth     = GW(g, w);
    p.lineCapStyle  = NSLineCapStyleRound;
    p.lineJoinStyle = NSLineJoinStyleRound;
    [p moveToPoint:NSMakePoint(GX(g, x1), GY(g, y1))];
    [p lineToPoint:NSMakePoint(GX(g, x2), GY(g, y2))];
    [c setStroke];
    [p stroke];
}

static void GTri(Grid g, CGFloat x1, CGFloat y1, CGFloat x2, CGFloat y2,
                 CGFloat x3, CGFloat y3, NSColor *c)
{
    NSBezierPath *p = [NSBezierPath bezierPath];
    [p moveToPoint:NSMakePoint(GX(g, x1), GY(g, y1))];
    [p lineToPoint:NSMakePoint(GX(g, x2), GY(g, y2))];
    [p lineToPoint:NSMakePoint(GX(g, x3), GY(g, y3))];
    [p closePath];
    [c setFill];
    [p fill];
}

static NSRect GRect(Grid g, CGFloat l, CGFloat t, CGFloat r, CGFloat b)
{
    return FSRectLTRB(GX(g, l), GY(g, t), GX(g, r), GY(g, b));
}

static void GStrokeRect(Grid g, CGFloat l, CGFloat t, CGFloat r, CGFloat b, CGFloat w, NSColor *c)
{
    NSBezierPath *p = [NSBezierPath bezierPathWithRect:GRect(g, l, t, r, b)];
    p.lineWidth = GW(g, w);
    [c setStroke];
    [p stroke];
}

// ---------------------------------------------------------------- 各アイコン

// New: 切り取り範囲を表すカギ括弧
static void IconNew(Grid g, NSColor *c)
{
    const CGFloat a = 4, b = 20, len = 5, w = 2;
    GLine(g, a, a, a + len, a, w, c);  GLine(g, a, a, a, a + len, w, c);
    GLine(g, b, a, b - len, a, w, c);  GLine(g, b, a, b, a + len, w, c);
    GLine(g, a, b, a + len, b, w, c);  GLine(g, a, b, a, b - len, w, c);
    GLine(g, b, b, b - len, b, w, c);  GLine(g, b, b, b, b - len, w, c);
}

// Hand: 表示位置を動かす手のひら。
// 同じ形を「少し太らせた濃い色」→「元の大きさの背景色」の順に重ねて縁を作る。
static void IconHand(Grid g, NSColor *c)
{
    for (int pass = 0; pass < 2; ++pass) {
        NSColor *col = (pass == 0) ? c : FSUiBg();
        const CGFloat e = (pass == 0) ? 1.0 : 0.0;   // 縁のぶんだけ広げる

        NSBezierPath *palm = [NSBezierPath bezierPathWithRoundedRect:
            GRect(g, 7 - e, 10 - e, 19.5 + e, 21 + e)
            xRadius:GU(g, 3.5) yRadius:GU(g, 3.5)];
        [col setFill];
        [palm fill];

        // 指は 3 本に留める。小さく描くと 4 本では隙間が潰れて塊に見えるため。
        GLine(g,  9.6, 12,  9.6, 5.2, 2.4 + e * 2, col);
        GLine(g, 13.0, 12, 13.0, 3.8, 2.4 + e * 2, col);
        GLine(g, 16.4, 12, 16.4, 5.0, 2.4 + e * 2, col);
        GLine(g,  8.0, 16,  4.4, 11.5, 2.6 + e * 2, col);   // 親指
    }
}

// Frame: 画像のまわりに付ける枠
static void IconFrame(Grid g, NSColor *c)
{
    GStrokeRect(g, 3.5, 5, 20.5, 19, 2.8, c);
    GStrokeRect(g, 7.5, 8.5, 16.5, 15.5, 1.0, c);
}

// Pen: フリーハンドを表す波線
static void IconPen(Grid g, NSColor *c)
{
    NSBezierPath *p = [NSBezierPath bezierPath];
    p.lineWidth     = GW(g, 2.4);
    p.lineCapStyle  = NSLineCapStyleRound;
    p.lineJoinStyle = NSLineJoinStyleRound;
    [p moveToPoint:NSMakePoint(GX(g, 3),  GY(g, 16))];
    [p lineToPoint:NSMakePoint(GX(g, 7),  GY(g, 9))];
    [p lineToPoint:NSMakePoint(GX(g, 11), GY(g, 16))];
    [p lineToPoint:NSMakePoint(GX(g, 15), GY(g, 8))];
    [p lineToPoint:NSMakePoint(GX(g, 20), GY(g, 14))];
    [c setStroke];
    [p stroke];
}

// Marker: 蛍光ペンで文字をなぞった様子
static void IconMarker(Grid g, NSColor *c)
{
    GLine(g, 3.5, 13, 20.5, 13, 9, FSRGB(255, 222, 90));   // 蛍光の帯
    GLine(g, 5.5, 13, 18.5, 13, 2, c);                     // 下の文字
    GLine(g, 5.5, 19, 15.5, 19, 1.6, c);
}

// Eraser: 触れたところを消す消しゴム
static void IconEraser(Grid g, NSColor *c)
{
    NSBezierPath *p = [NSBezierPath bezierPath];
    [p moveToPoint:NSMakePoint(GX(g, 4),  GY(g, 16))];
    [p lineToPoint:NSMakePoint(GX(g, 13), GY(g, 5))];
    [p lineToPoint:NSMakePoint(GX(g, 20), GY(g, 11))];
    [p lineToPoint:NSMakePoint(GX(g, 11), GY(g, 22))];
    [p closePath];
    p.lineWidth = GW(g, 1.8);
    [FSRGB(250, 250, 250) setFill];
    [p fill];
    [c setStroke];
    [p stroke];
}

// Delete: オブジェクトごと消す
static void IconDelete(Grid g, NSColor *c)
{
    GStrokeRect(g, 4, 5, 20, 19, 1.6, c);
    GLine(g, 8, 9, 16, 15, 2.2, c);
    GLine(g, 16, 9, 8, 15, 2.2, c);
}

// Wipe: 写真そのものを白く塗って消す。額縁を白い帯が横切る。
static void IconWipe(Grid g, NSColor *c)
{
    GStrokeRect(g, 3, 5, 21, 19, 1.6, c);            // 写真の枠
    GTri(g, 5.5, 17.5, 11, 9, 16.5, 17.5, c);        // 中身（山）
    GLine(g, 3, 18.5, 21, 6.5, 6.5, FSUiBg());       // 消した跡
    GLine(g, 3, 14.5, 21, 2.5, 1.4, c);              // 跡のふち
    GLine(g, 3, 22.5, 21, 10.5, 1.4, c);
}

static void IconArrow(Grid g, NSColor *c)
{
    GLine(g, 4, 20, 16, 8, 2.2, c);
    GTri(g, 20, 4, 12.5, 6, 18, 11.5, c);
}

static void IconBox(Grid g, NSColor *c)
{
    GStrokeRect(g, 4, 6, 20, 18, 2.2, c);
}

static void IconCircle(Grid g, NSColor *c)
{
    NSBezierPath *p = [NSBezierPath bezierPathWithOvalInRect:GRect(g, 4, 4, 20, 20)];
    p.lineWidth = GW(g, 2.2);
    [c setStroke];
    [p stroke];
}

// 爆発したような星形
static void IconStar(Grid g, NSColor *c)
{
    const int spikes = 10;
    const CGFloat cx = 12.0, cy = 12.0, R = 8.5, r2 = 4.4;
    NSBezierPath *p = [NSBezierPath bezierPath];
    for (int i = 0; i < spikes * 2; ++i) {
        const double t = M_PI * i / spikes - M_PI / 2.0;
        const CGFloat f = (i % 2 == 0) ? R : r2;
        const NSPoint q = NSMakePoint(GX(g, cx + f * cos(t)), GY(g, cy + f * sin(t)));
        if (i == 0) [p moveToPoint:q]; else [p lineToPoint:q];
    }
    [p closePath];
    p.lineWidth = GW(g, 1.8);
    [c setStroke];
    [p stroke];
}

// 中央に 1 文字だけ描く（Text と Number で使う）
static void GCenteredGlyph(Grid g, NSString *s, CGFloat sizeU, NSColor *c)
{
    NSDictionary *attrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:GU(g, sizeU) weight:NSFontWeightBold],
        NSForegroundColorAttributeName: c };
    const NSSize sz = [s sizeWithAttributes:attrs];
    [s drawAtPoint:NSMakePoint(g.x + (g.sz - sz.width) / 2, g.y + (g.sz - sz.height) / 2)
    withAttributes:attrs];
}

static void IconText(Grid g, NSColor *c)
{
    GCenteredGlyph(g, @"T", 19, c);
}

// Undo / Redo: 上を通る円弧 + 矢じり
static void GArc(Grid g, NSColor *c)
{
    NSBezierPath *p = [NSBezierPath bezierPath];
    p.lineWidth    = GW(g, 2.2);
    p.lineCapStyle = NSLineCapStyleRound;
    const NSPoint center = NSMakePoint(GX(g, 12), GY(g, 13));
    const CGFloat rx = GU(g, 7);
    // 反転した座標系では角度の回る向きが逆になる。
    // 「右端から上を通って左端へ」なので、ここでは clockwise を指定する。
    [p appendBezierPathWithArcWithCenter:center radius:rx
                              startAngle:0 endAngle:180 clockwise:YES];
    [c setStroke];
    [p stroke];
}

static void IconUndo(Grid g, NSColor *c)
{
    GArc(g, c);
    GTri(g, 5, 18.5, 1.6, 12, 8.4, 12, c);
}

static void IconRedo(Grid g, NSColor *c)
{
    GArc(g, c);
    GTri(g, 19, 18.5, 22.4, 12, 15.6, 12, c);
}

// Number: 手順を示す番号入りの丸
static void IconBadge(Grid g, NSColor *c)
{
    NSBezierPath *p = [NSBezierPath bezierPathWithOvalInRect:GRect(g, 3, 3, 21, 21)];
    [c setFill];
    [p fill];
    GCenteredGlyph(g, @"1", 15, FSUiBg());
}

// Save: 下向き矢印 + 受け皿の線
static void IconSave(Grid g, NSColor *c)
{
    GLine(g, 12, 3.5, 12, 13, 2.2, c);
    GTri(g, 12, 18, 7, 12, 17, 12, c);
    GLine(g, 4.5, 20.5, 19.5, 20.5, 2.2, c);
}

// Save As: 保存 + ペン先（名前を付けて保存）
static void IconSaveAs(Grid g, NSColor *c)
{
    GLine(g, 9, 4, 9, 12, 2.0, c);
    GTri(g, 9, 16.5, 4.5, 11, 13.5, 11, c);
    GLine(g, 3, 20.5, 21, 20.5, 2.0, c);
    GLine(g, 15, 11, 20.5, 5.5, 2.0, c);      // ペン先
    GTri(g, 22, 4, 18.5, 4.5, 21.5, 7.5, c);
}

// Copy: 2 枚の重なった紙
static void IconCopy(Grid g, NSColor *c)
{
    GStrokeRect(g, 4, 3, 15, 16, 2, c);      // 奥

    NSBezierPath *front = [NSBezierPath bezierPathWithRect:GRect(g, 9, 8, 20, 21)];
    front.lineWidth = GW(g, 2);
    [FSUiBg() setFill];                       // 手前（奥を隠す）
    [front fill];
    [c setStroke];
    [front stroke];
}

void FSDrawIcon(NSInteger btnId, NSRect box, NSColor *color)
{
    Grid g = { box.origin.x, box.origin.y, MIN(box.size.width, box.size.height) };

    [NSGraphicsContext saveGraphicsState];
    switch (btnId) {
    case FSBtnNew:    IconNew(g, color);    break;
    case FSBtnHand:   IconHand(g, color);   break;
    case FSBtnPen:    IconPen(g, color);    break;
    case FSBtnMark:   IconMarker(g, color); break;
    case FSBtnErase:  IconEraser(g, color); break;
    case FSBtnDel:    IconDelete(g, color); break;
    case FSBtnWipe:   IconWipe(g, color);   break;
    case FSBtnArrow:  IconArrow(g, color);  break;
    case FSBtnBox:    IconBox(g, color);    break;
    case FSBtnCircle: IconCircle(g, color); break;
    case FSBtnStar:   IconStar(g, color);   break;
    case FSBtnText:   IconText(g, color);   break;
    case FSBtnBadge:  IconBadge(g, color);  break;
    case FSBtnFrame:  IconFrame(g, color);  break;
    case FSBtnUndo:   IconUndo(g, color);   break;
    case FSBtnRedo:   IconRedo(g, color);   break;
    case FSBtnSave:   IconSave(g, color);   break;
    case FSBtnSaveAs: IconSaveAs(g, color); break;
    case FSBtnCopy:   IconCopy(g, color);   break;
    default: break;
    }
    [NSGraphicsContext restoreGraphicsState];
}

// ---------------------------------------------------------------- メニューバーのアイコン

NSImage *FSMakeStatusItemImage(CGFloat size)
{
    NSImage *img = [NSImage imageWithSize:NSMakeSize(size, size) flipped:NO
                           drawingHandler:^BOOL(NSRect rect) {
        // 四隅のカギ括弧だけ。メニューバーの小ささでも「切り取り」と分かる形にする。
        // 枠で囲むと 18px では中が潰れて四角の重なりにしか見えなくなる。
        NSColor *c = [NSColor blackColor];   // テンプレートなので実際の色は系統に任せる
        const CGFloat s = size / 24.0;
        const CGFloat a = 3.0 * s, b = size - 3.0 * s;   // 角の位置
        const CGFloat len = 6.0 * s;                     // 腕の長さ

        NSBezierPath *marks = [NSBezierPath bezierPath];
        marks.lineWidth = 2.2 * s;
        marks.lineCapStyle  = NSLineCapStyleRound;
        marks.lineJoinStyle = NSLineJoinStyleRound;

        const CGFloat xs[2] = { a, b };
        const CGFloat ys[2] = { a, b };
        for (int i = 0; i < 2; ++i) {
            for (int j = 0; j < 2; ++j) {
                const CGFloat x = xs[i], y = ys[j];
                const CGFloat dx = (i == 0) ? len : -len;
                const CGFloat dy = (j == 0) ? len : -len;
                [marks moveToPoint:NSMakePoint(x + dx, y)];
                [marks lineToPoint:NSMakePoint(x, y)];
                [marks lineToPoint:NSMakePoint(x, y + dy)];
            }
        }
        [c setStroke];
        [marks stroke];
        return YES;
    }];
    img.template = YES;   // メニューバーの明暗に自動で合わせる
    return img;
}

// ---------------------------------------------------------------- 十字カーソル

// システムの十字よりも中心が抜けていて狙いを定めやすい（Windows 版と同じ設計）
NSCursor *FSCrosshairCursor(void)
{
    static NSCursor *cursor = nil;
    if (cursor) return cursor;

    const CGFloat size = 32;
    NSImage *img = [NSImage imageWithSize:NSMakeSize(size, size) flipped:NO
                           drawingHandler:^BOOL(NSRect rect) {
        const CGFloat c = size / 2;
        const CGFloat gap = 4;      // 中心の抜き
        const CGFloat len = c - 2;  // 腕の長さ

        // 黒い縁取り → 白い芯の順に重ねる。明るい背景でも暗い背景でも見える。
        for (int pass = 0; pass < 2; ++pass) {
            NSBezierPath *p = [NSBezierPath bezierPath];
            p.lineWidth = (pass == 0) ? 3.0 : 1.0;
            [p moveToPoint:NSMakePoint(c - len, c)]; [p lineToPoint:NSMakePoint(c - gap, c)];
            [p moveToPoint:NSMakePoint(c + gap, c)]; [p lineToPoint:NSMakePoint(c + len, c)];
            [p moveToPoint:NSMakePoint(c, c - len)]; [p lineToPoint:NSMakePoint(c, c - gap)];
            [p moveToPoint:NSMakePoint(c, c + gap)]; [p lineToPoint:NSMakePoint(c, c + len)];
            [(pass == 0 ? [NSColor colorWithWhite:0 alpha:0.85] : [NSColor whiteColor]) setStroke];
            [p stroke];
        }
        return YES;
    }];

    cursor = [[NSCursor alloc] initWithImage:img hotSpot:NSMakePoint(size / 2, size / 2)];
    return cursor;
}
