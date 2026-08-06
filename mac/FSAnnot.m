#import "FSAnnot.h"

@implementation FSHole
- (id)copyWithZone:(NSZone *)zone
{
    FSHole *h = [[FSHole allocWithZone:zone] init];
    h.center = _center;
    h.radius = _radius;
    return h;
}
@end

@implementation FSAnnot

- (instancetype)init
{
    if (!(self = [super init])) return nil;
    _tool  = FSToolNone;
    _pts   = [NSMutableArray array];
    _holes = [NSMutableArray array];
    _color = FSColorMake(255, 60, 60);
    _width = 3;
    _size  = 20;
    _text  = @"";
    return self;
}

- (id)copyWithZone:(NSZone *)zone
{
    FSAnnot *c = [[FSAnnot allocWithZone:zone] init];
    c.tool  = _tool;
    c.a     = _a;
    c.b     = _b;
    c.pts   = [_pts mutableCopy];
    c.color = _color;
    c.width = _width;
    c.size  = _size;
    c.num   = _num;
    c.text  = [_text copy];
    c.ext   = _ext;
    // 穴も複製する。履歴に積んだ状態が後から書き換わらないようにするため。
    NSMutableArray *holes = [NSMutableArray arrayWithCapacity:_holes.count];
    for (FSHole *h in _holes) [holes addObject:[h copy]];
    c.holes = holes;
    return c;
}

- (void)addPoint:(CGPoint)p { [_pts addObject:[NSValue valueWithPoint:p]]; }
- (CGPoint)lastPoint { return _pts.count ? _pts.lastObject.pointValue : CGPointZero; }

@end

// ---------------------------------------------------------------- 補助

// 画像座標 -> 描画先座標
static inline CGPoint Tx(CGPoint p, CGFloat s, CGFloat ox, CGFloat oy)
{
    return CGPointMake(round(p.x * s) + ox, round(p.y * s) + oy);
}

// 太線を丸い端点・接合でつなぐ経路（フリーハンドと矢印の軸に使う）
static NSBezierPath *RoundPath(CGFloat width)
{
    NSBezierPath *p = [NSBezierPath bezierPath];
    p.lineWidth  = MAX(1.0, width);
    p.lineCapStyle  = NSLineCapStyleRound;
    p.lineJoinStyle = NSLineJoinStyleRound;
    return p;
}

static NSBezierPath *PolylinePath(NSArray<NSValue *> *pts, CGFloat scale, CGFloat ox, CGFloat oy, CGFloat width)
{
    NSBezierPath *p = RoundPath(width);
    for (NSUInteger i = 0; i < pts.count; ++i) {
        const CGPoint q = Tx(pts[i].pointValue, scale, ox, oy);
        if (i == 0) [p moveToPoint:q];
        else        [p lineToPoint:q];
    }
    return p;
}

NSFont *FSAnnotFont(int size)
{
    return [NSFont systemFontOfSize:MAX(8, size) weight:NSFontWeightSemibold];
}

static NSDictionary *TextAttrs(int size, FSColor color)
{
    return @{ NSFontAttributeName: FSAnnotFont(size),
              NSForegroundColorAttributeName: FSColorToNS(color) };
}

void FSMeasureAnnotText(FSAnnot *an)
{
    an.ext = NSZeroSize;
    if (an.tool != FSToolText || !an.text.length) return;
    an.ext = [an.text sizeWithAttributes:TextAttrs(an.size, an.color)];
}

// a-b を対角とする矩形に内接する輪郭を作る。
// 円は 48 分割の楕円、星は 12 本の棘を持つ爆発マーク。
NSArray<NSValue *> *FSShapeOutline(FSAnnot *an)
{
    NSMutableArray<NSValue *> *pts = [NSMutableArray array];
    const CGFloat cx = (an.a.x + an.b.x) * 0.5;
    const CGFloat cy = (an.a.y + an.b.y) * 0.5;
    const CGFloat rx = fabs(an.b.x - an.a.x) * 0.5;
    const CGFloat ry = fabs(an.b.y - an.a.y) * 0.5;
    if (rx < 1.0 || ry < 1.0) return pts;

    if (an.tool == FSToolEllipse) {
        const int n = 48;
        for (int i = 0; i < n; ++i) {
            const double t = 2.0 * M_PI * i / n;
            [pts addObject:[NSValue valueWithPoint:
                CGPointMake(round(cx + rx * cos(t)), round(cy + ry * sin(t)))]];
        }
        return pts;
    }
    if (an.tool == FSToolStar) {
        const int spikes = 12;
        const double inner = 0.52;          // 谷の深さ
        for (int i = 0; i < spikes * 2; ++i) {
            const double t = M_PI * i / spikes - M_PI / 2.0;
            const double f = (i % 2 == 0) ? 1.0 : inner;
            [pts addObject:[NSValue valueWithPoint:
                CGPointMake(round(cx + rx * f * cos(t)), round(cy + ry * f * sin(t)))]];
        }
        return pts;
    }
    return pts;
}

// ---------------------------------------------------------------- 描画

static void DrawAnnotCore(FSAnnot *an, CGFloat scale, CGFloat offX, CGFloat offY)
{
    const CGFloat w = MAX(1.0, round(FSEffectiveWidth(an.width, an.tool) * scale));
    NSColor *color = FSColorToNS(an.color);

    switch (an.tool) {
    case FSToolHighlight: {
        // GDI と違って半透明がそのまま描けるので、マスクを作る必要はない
        if (!an.pts.count) break;
        NSColor *c = [color colorWithAlphaComponent:kFSHighlightAlpha];
        [c setStroke];
        [c setFill];
        if (an.pts.count >= 2) {
            [PolylinePath(an.pts, scale, offX, offY, w) stroke];
        } else {
            const CGPoint p = Tx(an.pts[0].pointValue, scale, offX, offY);
            const CGFloat r = MAX(1.0, w / 2);
            [[NSBezierPath bezierPathWithOvalInRect:
                NSMakeRect(p.x - r, p.y - r, r * 2, r * 2)] fill];
        }
        break;
    }

    case FSToolWipe:
    case FSToolPen: {
        [color setStroke];
        [color setFill];
        if (an.pts.count < 2) {
            // 点を打っただけの場合は小さな丸を描く
            if (an.pts.count == 1) {
                const CGPoint p = Tx(an.pts[0].pointValue, scale, offX, offY);
                const CGFloat r = MAX(1.0, w / 2);
                [[NSBezierPath bezierPathWithOvalInRect:
                    NSMakeRect(p.x - r, p.y - r, r * 2, r * 2)] fill];
            }
            break;
        }
        [PolylinePath(an.pts, scale, offX, offY, w) stroke];
        break;
    }

    case FSToolArrow: {
        const CGPoint a = Tx(an.a, scale, offX, offY);
        const CGPoint b = Tx(an.b, scale, offX, offY);
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double len = sqrt(dx * dx + dy * dy);
        if (len < 2.0) break;

        const double ux = dx / len, uy = dy / len;
        double head = MAX(12.0, w * 4.5);
        if (head > len * 0.6) head = len * 0.6;
        const CGPoint base = CGPointMake(b.x - ux * head, b.y - uy * head);

        [color setStroke];
        [color setFill];

        NSBezierPath *shaft = RoundPath(w);
        [shaft moveToPoint:a];
        [shaft lineToPoint:base];
        [shaft stroke];

        const double px = -uy, py = ux;
        const double hw = head * 0.45;
        NSBezierPath *tri = [NSBezierPath bezierPath];
        [tri moveToPoint:b];
        [tri lineToPoint:CGPointMake(base.x + px * hw, base.y + py * hw)];
        [tri lineToPoint:CGPointMake(base.x - px * hw, base.y - py * hw)];
        [tri closePath];
        [tri fill];
        break;
    }

    case FSToolRect: {
        const CGPoint a = Tx(an.a, scale, offX, offY);
        const CGPoint b = Tx(an.b, scale, offX, offY);
        NSRect r = FSRectLTRB(MIN(a.x, b.x), MIN(a.y, b.y), MAX(a.x, b.x), MAX(a.y, b.y));
        NSBezierPath *p = [NSBezierPath bezierPathWithRect:r];
        p.lineWidth = w;
        [color setStroke];
        [p stroke];
        break;
    }

    case FSToolEllipse:
    case FSToolStar: {
        NSArray<NSValue *> *outline = FSShapeOutline(an);
        if (outline.count < 3) break;
        NSBezierPath *p = PolylinePath(outline, scale, offX, offY, w);
        [p closePath];
        [color setStroke];
        [p stroke];
        break;
    }

    case FSToolBadge: {
        const CGFloat r = MAX(2.0, round(FSBadgeRadius(an.width) * scale));
        const CGPoint c = Tx(an.a, scale, offX, offY);
        NSColor *edge = FSColorToNS(FSBadgeTextColor(an.color));

        NSBezierPath *circle = [NSBezierPath bezierPathWithOvalInRect:
            NSMakeRect(c.x - r, c.y - r, r * 2, r * 2)];
        circle.lineWidth = MAX(1.0, r / 8);
        [color setFill];
        [circle fill];
        [edge setStroke];
        [circle stroke];

        NSString *num = [NSString stringWithFormat:@"%d", an.num];
        // 桁数が増えても丸からはみ出さないように縮める
        const int digits = (int)num.length;
        const int fh = MAX(6, (int)(r * ((digits >= 3) ? 0.9 : (digits == 2) ? 1.15 : 1.35)));
        NSDictionary *attrs = @{ NSFontAttributeName: FSAnnotFont(fh),
                                 NSForegroundColorAttributeName: edge };
        const NSSize sz = [num sizeWithAttributes:attrs];
        [num drawAtPoint:NSMakePoint(c.x - sz.width / 2, c.y - sz.height / 2) withAttributes:attrs];
        break;
    }

    case FSToolText: {
        if (!an.text.length) break;
        const CGPoint a = Tx(an.a, scale, offX, offY);
        const int h = MAX(8, (int)round(an.size * scale));
        [an.text drawAtPoint:a withAttributes:TextAttrs(h, an.color)];
        break;
    }

    default:
        break;
    }
}

void FSDrawAnnot(FSAnnot *an, CGFloat scale, CGFloat offX, CGFloat offY)
{
    if (!an.holes.count) {
        DrawAnnotCore(an, scale, offX, offY);
        return;
    }

    // 消された箇所をクリップから外してから描く。
    // こうすると図形の形はそのままに、当たった部分だけが欠ける。
    [NSGraphicsContext saveGraphicsState];
    {
        // 全体の矩形から円を引く（even-odd）
        NSBezierPath *clip = [NSBezierPath bezierPathWithRect:NSMakeRect(-1e6, -1e6, 2e6, 2e6)];
        for (FSHole *h in an.holes) {
            const CGPoint c = Tx(h.center, scale, offX, offY);
            const CGFloat r = MAX(1.0, round(h.radius * scale));
            [clip appendBezierPathWithOvalInRect:NSMakeRect(c.x - r, c.y - r, r * 2, r * 2)];
        }
        clip.windingRule = NSWindingRuleEvenOdd;
        [clip addClip];
        DrawAnnotCore(an, scale, offX, offY);
    }
    [NSGraphicsContext restoreGraphicsState];
}

// ---------------------------------------------------------------- 範囲

// 幾何的な素の外接矩形
static NSRect RawRect(FSAnnot *an)
{
    if (an.tool == FSToolText) {
        const CGFloat w = (an.ext.width  > 0) ? an.ext.width  : an.text.length * an.size;
        const CGFloat h = (an.ext.height > 0) ? an.ext.height : an.size + an.size / 3.0;
        return NSMakeRect(an.a.x, an.a.y, w, h);
    }
    if (an.tool == FSToolBadge) {
        const CGFloat rad = FSBadgeRadius(an.width);
        return FSRectLTRB(an.a.x - rad, an.a.y - rad, an.a.x + rad + 1, an.a.y + rad + 1);
    }
    if (FSIsStrokeTool(an.tool)) {
        if (!an.pts.count) return NSZeroRect;
        CGPoint p0 = an.pts[0].pointValue;
        CGFloat l = p0.x, t = p0.y, r = p0.x, b = p0.y;
        for (NSValue *v in an.pts) {
            const CGPoint p = v.pointValue;
            l = MIN(l, p.x); t = MIN(t, p.y);
            r = MAX(r, p.x); b = MAX(b, p.y);
        }
        return FSRectLTRB(l, t, r, b);
    }
    return FSRectLTRB(MIN(an.a.x, an.b.x), MIN(an.a.y, an.b.y),
                      MAX(an.a.x, an.b.x), MAX(an.a.y, an.b.y));
}

NSRect FSAnnotBounds(FSAnnot *an)
{
    const int ew = FSEffectiveWidth(an.width, an.tool);
    const CGFloat m = (an.tool == FSToolText) ? 12 : ew * 3 + 24;
    return FSInflate(RawRect(an), m, m);
}

NSRect FSAnnotExtent(FSAnnot *an)
{
    NSRect r = RawRect(an);
    if (an.tool == FSToolText) return FSInflate(r, 2, 2);

    // 線幅の半分 + 矢じりのぶんだけ広げる
    const int ew = FSEffectiveWidth(an.width, an.tool);
    const CGFloat m = ew / 2.0 + 2 + (an.tool == FSToolArrow ? ew * 2.3 : 0);
    return FSInflate(r, m, m);
}

// ---------------------------------------------------------------- 当たり判定

static CGFloat DistToSeg(CGPoint p, CGPoint a, CGPoint b)
{
    const double vx = b.x - a.x, vy = b.y - a.y;
    const double wx = p.x - a.x, wy = p.y - a.y;
    const double len2 = vx * vx + vy * vy;
    double t = (len2 > 0.0) ? (wx * vx + wy * vy) / len2 : 0.0;
    t = FSClampF(t, 0.0, 1.0);
    const double dx = wx - t * vx, dy = wy - t * vy;
    return sqrt(dx * dx + dy * dy);
}

static BOOL InHoles(FSAnnot *an, CGPoint p)
{
    for (FSHole *h in an.holes) {
        const double dx = p.x - h.center.x, dy = p.y - h.center.y;
        if (sqrt(dx * dx + dy * dy) <= h.radius) return YES;
    }
    return NO;
}

BOOL FSAnnotHitTest(FSAnnot *an, CGPoint p, CGFloat tol)
{
    // すでに消してある穴の中なら、そこには何も残っていない
    if (InHoles(an, p)) return NO;

    const CGFloat r = tol + FSEffectiveWidth(an.width, an.tool) / 2.0 + 1.0;

    switch (an.tool) {
    case FSToolPen:
    case FSToolWipe:
    case FSToolHighlight: {
        if (!an.pts.count) return NO;
        if (an.pts.count == 1) {
            const CGPoint q = an.pts[0].pointValue;
            const double dx = p.x - q.x, dy = p.y - q.y;
            return sqrt(dx * dx + dy * dy) <= r;
        }
        for (NSUInteger i = 1; i < an.pts.count; ++i)
            if (DistToSeg(p, an.pts[i - 1].pointValue, an.pts[i].pointValue) <= r) return YES;
        return NO;
    }
    case FSToolArrow:
        return DistToSeg(p, an.a, an.b) <= r;

    case FSToolRect: {
        const NSRect q = RawRect(an);
        const CGPoint c1 = CGPointMake(FSMinX(q), FSMinY(q));
        const CGPoint c2 = CGPointMake(FSMaxX(q), FSMinY(q));
        const CGPoint c3 = CGPointMake(FSMaxX(q), FSMaxY(q));
        const CGPoint c4 = CGPointMake(FSMinX(q), FSMaxY(q));
        return DistToSeg(p, c1, c2) <= r || DistToSeg(p, c2, c3) <= r
            || DistToSeg(p, c3, c4) <= r || DistToSeg(p, c4, c1) <= r;
    }
    case FSToolEllipse:
    case FSToolStar: {
        NSArray<NSValue *> *o = FSShapeOutline(an);
        if (o.count < 3) return NO;
        for (NSUInteger i = 0; i < o.count; ++i) {
            const CGPoint a = o[i].pointValue;
            const CGPoint b = o[(i + 1) % o.count].pointValue;
            if (DistToSeg(p, a, b) <= r) return YES;
        }
        return NO;
    }
    case FSToolBadge: {
        const double dx = p.x - an.a.x, dy = p.y - an.a.y;
        return sqrt(dx * dx + dy * dy) <= FSBadgeRadius(an.width) + tol;
    }
    case FSToolText:
        return NSPointInRect(p, FSInflate(RawRect(an), tol, tol));

    default:
        return NO;
    }
}

// 輪郭をたどって、まだ残っている部分があるか調べる。
// 全部が穴に入っていれば、その注釈はもう見えない。
BOOL FSAnnotErasedAway(FSAnnot *an)
{
    if (!an.holes.count || FSIsStrokeTool(an.tool)) return NO;

    // 線分上に点を撒く。1 点でも穴の外にあれば「まだ見えている」
    BOOL (^alive)(CGPoint, CGPoint) = ^BOOL(CGPoint a, CGPoint b) {
        const double dx = b.x - a.x, dy = b.y - a.y;
        const int n = MAX(2, (int)(sqrt(dx * dx + dy * dy) / 3.0) + 1);
        for (int i = 0; i <= n; ++i) {
            const CGPoint p = CGPointMake(round(a.x + dx * i / n), round(a.y + dy * i / n));
            if (!InHoles(an, p)) return YES;
        }
        return NO;
    };

    switch (an.tool) {
    case FSToolArrow:
        return !alive(an.a, an.b);

    case FSToolRect: {
        const NSRect q = RawRect(an);
        const CGPoint c1 = CGPointMake(FSMinX(q), FSMinY(q));
        const CGPoint c2 = CGPointMake(FSMaxX(q), FSMinY(q));
        const CGPoint c3 = CGPointMake(FSMaxX(q), FSMaxY(q));
        const CGPoint c4 = CGPointMake(FSMinX(q), FSMaxY(q));
        return !(alive(c1, c2) || alive(c2, c3) || alive(c3, c4) || alive(c4, c1));
    }
    case FSToolEllipse:
    case FSToolStar: {
        NSArray<NSValue *> *o = FSShapeOutline(an);
        if (o.count < 3) return NO;
        for (NSUInteger i = 0; i < o.count; ++i)
            if (alive(o[i].pointValue, o[(i + 1) % o.count].pointValue)) return NO;
        return YES;
    }
    case FSToolBadge:
    case FSToolText: {
        const NSRect q = RawRect(an);
        for (int gy = 0; gy <= 4; ++gy)
            for (int gx = 0; gx <= 8; ++gx) {
                const CGPoint p = CGPointMake(FSMinX(q) + q.size.width  * gx / 8.0,
                                              FSMinY(q) + q.size.height * gy / 4.0);
                if (!InHoles(an, p)) return NO;
            }
        return YES;
    }
    default:
        return NO;
    }
}

BOOL FSAddHole(FSAnnot *an, CGPoint center, CGFloat r)
{
    if (r < 1.0) return NO;
    // 触れていない、あるいは既に開いた穴の中なら何もしない。
    // 後者のおかげで、同じ場所をなぞり続けても穴が際限なく増えない。
    if (!FSAnnotHitTest(an, center, r)) return NO;
    FSHole *h = [[FSHole alloc] init];
    h.center = center;
    h.radius = round(r);
    [an.holes addObject:h];
    return YES;
}

NSArray<FSAnnot *> *FSEraseFromStroke(FSAnnot *an, CGPoint center, CGFloat r)
{
    if (!FSIsStrokeTool(an.tool) || !an.pts.count) return @[an];

    const CGFloat rr = r + FSEffectiveWidth(an.width, an.tool) / 2.0;
    NSMutableArray<FSAnnot *> *out = [NSMutableArray array];
    NSMutableArray<NSValue *> *run = [NSMutableArray array];
    __block BOOL removedAny = NO;

    void (^flush)(void) = ^{
        if (!run.count) return;
        FSAnnot *a = [an copy];
        a.pts = [run mutableCopy];
        [out addObject:a];
        [run removeAllObjects];
    };

    for (NSValue *v in an.pts) {
        const CGPoint p = v.pointValue;
        const double dx = p.x - center.x, dy = p.y - center.y;
        if (sqrt(dx * dx + dy * dy) <= rr) { removedAny = YES; flush(); }
        else                                [run addObject:v];
    }
    flush();

    if (!removedAny) return @[an];

    // 消し残った 1 点だけの断片は見た目のゴミになるので落とす
    NSMutableArray<FSAnnot *> *kept = [NSMutableArray array];
    for (FSAnnot *a in out) if (a.pts.count >= 2) [kept addObject:a];
    return kept;
}
