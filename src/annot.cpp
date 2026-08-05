#include "annot.h"
#include "capture.h"
#include <cmath>

// 画像座標 -> 描画先座標
static inline POINT Tx(POINT p, double s, int ox, int oy)
{
    return { (LONG)lround(p.x * s) + ox, (LONG)lround(p.y * s) + oy };
}

// 太線を丸い端点・接合でつなぐペン（フリーハンドと矢印の軸に使う）
static HPEN MakeRoundPen(int width, COLORREF color)
{
    LOGBRUSH lb = {};
    lb.lbStyle = BS_SOLID;
    lb.lbColor = color;
    return ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                        (DWORD)std::max(1, width), &lb, 0, nullptr);
}

// 蛍光ペン: GDI には半透明描画が無いので、
// いったん白いマスクを作り、色と透過度を与えてからアルファ合成する。
static void DrawHighlight(HDC dc, const Annot& an, double scale, int offX, int offY)
{
    if (an.pts.empty()) return;

    const int hw = std::max(1, (int)lround(EffectiveWidth(an.width, an.tool) * scale));

    std::vector<POINT> pts;
    pts.reserve(an.pts.size());
    for (const POINT& p : an.pts) pts.push_back(Tx(p, scale, offX, offY));

    RECT bb = { pts[0].x, pts[0].y, pts[0].x, pts[0].y };
    for (const POINT& p : pts) {
        bb.left   = std::min(bb.left,   p.x);
        bb.top    = std::min(bb.top,    p.y);
        bb.right  = std::max(bb.right,  p.x);
        bb.bottom = std::max(bb.bottom, p.y);
    }
    InflateRect(&bb, hw / 2 + 2, hw / 2 + 2);

    const int bw = bb.right - bb.left;
    const int bh = bb.bottom - bb.top;
    if (bw <= 0 || bh <= 0) return;
    if ((long long)bw * bh > 64LL * 1024 * 1024) return;   // 念のための安全弁

    Dib m;
    if (!CreateDib32(bw, bh, m)) return;
    memset(m.bits, 0, (size_t)bw * bh * 4);

    HDC mdc = CreateCompatibleDC(nullptr);
    if (!mdc) { m.Reset(); return; }
    HGDIOBJ mold = SelectObject(mdc, m.bmp);

    // 白でストロークを描いてマスクにする
    HPEN pen = MakeRoundPen(hw, RGB(255, 255, 255));
    HGDIOBJ op = SelectObject(mdc, pen);
    if (pts.size() >= 2) {
        std::vector<POINT> sh;
        sh.reserve(pts.size());
        for (const POINT& p : pts) sh.push_back({ p.x - bb.left, p.y - bb.top });
        Polyline(mdc, sh.data(), (int)sh.size());
    } else {
        HBRUSH br = CreateSolidBrush(RGB(255, 255, 255));
        HGDIOBJ ob = SelectObject(mdc, br);
        const int r  = std::max(1, hw / 2);
        const int cx = pts[0].x - bb.left, cy = pts[0].y - bb.top;
        Ellipse(mdc, cx - r, cy - r, cx + r + 1, cy + r + 1);
        SelectObject(mdc, ob);
        DeleteObject(br);
    }
    SelectObject(mdc, op);
    DeleteObject(pen);
    GdiFlush();

    // マスクを「色つき半透明（乗算済みアルファ）」に変換する
    const BYTE A  = kHighlightAlpha;
    const BYTE pr = (BYTE)(GetRValue(an.color) * A / 255);
    const BYTE pg = (BYTE)(GetGValue(an.color) * A / 255);
    const BYTE pb = (BYTE)(GetBValue(an.color) * A / 255);

    BYTE* px = (BYTE*)m.bits;
    for (size_t i = 0, n = (size_t)bw * bh; i < n; ++i) {
        BYTE* q = px + i * 4;
        if (q[0] || q[1] || q[2]) { q[0] = pb; q[1] = pg; q[2] = pr; q[3] = A; }
        else                      { q[0] = q[1] = q[2] = q[3] = 0; }
    }

    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    AlphaBlend(dc, bb.left, bb.top, bw, bh, mdc, 0, 0, bw, bh, bf);

    SelectObject(mdc, mold);
    DeleteDC(mdc);
    m.Reset();
}

// a-b を対角とする矩形に内接する輪郭を作る。
// Ellipse は 48 分割の楕円、Star は 12 本の棘を持つ爆発マーク。
std::vector<POINT> ShapeOutline(const Annot& an)
{
    std::vector<POINT> pts;
    const double cx = (an.a.x + an.b.x) * 0.5;
    const double cy = (an.a.y + an.b.y) * 0.5;
    const double rx = std::abs(an.b.x - an.a.x) * 0.5;
    const double ry = std::abs(an.b.y - an.a.y) * 0.5;
    if (rx < 1.0 || ry < 1.0) return pts;

    if (an.tool == Tool::Ellipse) {
        const int n = 48;
        pts.reserve(n);
        for (int i = 0; i < n; ++i) {
            const double t = 2.0 * 3.14159265358979 * i / n;
            pts.push_back({ (LONG)lround(cx + rx * std::cos(t)),
                            (LONG)lround(cy + ry * std::sin(t)) });
        }
        return pts;
    }

    if (an.tool == Tool::Star) {
        const int spikes = 12;
        const double inner = 0.52;          // 谷の深さ
        pts.reserve(spikes * 2);
        for (int i = 0; i < spikes * 2; ++i) {
            const double t = 3.14159265358979 * i / spikes - 3.14159265358979 / 2.0;
            const double f = (i % 2 == 0) ? 1.0 : inner;
            pts.push_back({ (LONG)lround(cx + rx * f * std::cos(t)),
                            (LONG)lround(cy + ry * f * std::sin(t)) });
        }
        return pts;
    }
    return pts;
}

static void DrawAnnotCore(HDC dc, const Annot& an, double scale, int offX, int offY)
{
    const int w = std::max(1, (int)lround(EffectiveWidth(an.width, an.tool) * scale));

    switch (an.tool) {
    case Tool::Highlight:
        DrawHighlight(dc, an, scale, offX, offY);
        break;

    case Tool::Wipe:
    case Tool::Pen: {
        if (an.pts.size() < 2) {
            // 点を打っただけの場合は小さな丸を描く
            if (an.pts.size() == 1) {
                POINT p = Tx(an.pts[0], scale, offX, offY);
                HBRUSH br = CreateSolidBrush(an.color);
                HGDIOBJ ob = SelectObject(dc, br);
                HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
                const int r = std::max(1, w / 2);
                Ellipse(dc, p.x - r, p.y - r, p.x + r + 1, p.y + r + 1);
                SelectObject(dc, op);
                SelectObject(dc, ob);
                DeleteObject(br);
            }
            break;
        }
        std::vector<POINT> pts;
        pts.reserve(an.pts.size());
        for (const POINT& p : an.pts) pts.push_back(Tx(p, scale, offX, offY));

        HPEN pen = MakeRoundPen(w, an.color);
        HGDIOBJ op = SelectObject(dc, pen);
        Polyline(dc, pts.data(), (int)pts.size());
        SelectObject(dc, op);
        DeleteObject(pen);
        break;
    }
    case Tool::Arrow: {
        const POINT a = Tx(an.a, scale, offX, offY);
        const POINT b = Tx(an.b, scale, offX, offY);

        const double dx = (double)(b.x - a.x);
        const double dy = (double)(b.y - a.y);
        const double len = std::sqrt(dx * dx + dy * dy);
        if (len < 2.0) break;

        const double ux = dx / len, uy = dy / len;
        double head = std::max(12.0, w * 4.5);
        if (head > len * 0.6) head = len * 0.6;

        const POINT base = { (LONG)(b.x - ux * head), (LONG)(b.y - uy * head) };

        HPEN pen = MakeRoundPen(w, an.color);
        HGDIOBJ op = SelectObject(dc, pen);
        MoveToEx(dc, a.x, a.y, nullptr);
        LineTo(dc, base.x, base.y);
        SelectObject(dc, op);
        DeleteObject(pen);

        const double px = -uy, py = ux;
        const double hw = head * 0.45;
        POINT tri[3] = {
            { b.x, b.y },
            { (LONG)(base.x + px * hw), (LONG)(base.y + py * hw) },
            { (LONG)(base.x - px * hw), (LONG)(base.y - py * hw) },
        };
        HBRUSH br = CreateSolidBrush(an.color);
        HPEN   tp = CreatePen(PS_SOLID, 1, an.color);
        HGDIOBJ ob = SelectObject(dc, br);
        HGDIOBJ op2 = SelectObject(dc, tp);
        Polygon(dc, tri, 3);
        SelectObject(dc, op2);
        SelectObject(dc, ob);
        DeleteObject(tp);
        DeleteObject(br);
        break;
    }
    case Tool::Rect: {
        const POINT a = Tx(an.a, scale, offX, offY);
        const POINT b = Tx(an.b, scale, offX, offY);

        HPEN pen = CreatePen(PS_SOLID, w, an.color);
        HGDIOBJ op = SelectObject(dc, pen);
        HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, std::min(a.x, b.x), std::min(a.y, b.y),
                      std::max(a.x, b.x), std::max(a.y, b.y));
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(pen);
        break;
    }
    case Tool::Ellipse:
    case Tool::Star: {
        std::vector<POINT> outline = ShapeOutline(an);
        if (outline.size() < 3) break;
        for (POINT& p : outline) p = Tx(p, scale, offX, offY);
        outline.push_back(outline.front());     // 閉じる

        HPEN pen = MakeRoundPen(w, an.color);
        HGDIOBJ op = SelectObject(dc, pen);
        Polyline(dc, outline.data(), (int)outline.size());
        SelectObject(dc, op);
        DeleteObject(pen);
        break;
    }
    case Tool::Badge: {
        const int r = std::max(2, (int)lround(BadgeRadius(an.width) * scale));
        const POINT c = Tx(an.a, scale, offX, offY);

        HBRUSH br = CreateSolidBrush(an.color);
        HPEN   pn = CreatePen(PS_SOLID, std::max(1, r / 8), BadgeTextColor(an.color));
        HGDIOBJ ob = SelectObject(dc, br);
        HGDIOBJ op = SelectObject(dc, pn);
        Ellipse(dc, c.x - r, c.y - r, c.x + r + 1, c.y + r + 1);
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(pn);
        DeleteObject(br);

        wchar_t buf[16];
        wsprintfW(buf, L"%d", an.num);
        const int n = (int)wcslen(buf);
        // 桁数が増えても丸からはみ出さないように縮める
        const int fh = std::max(6, (int)(r * ((n >= 3) ? 0.9 : (n == 2) ? 1.15 : 1.35)));

        HFONT f = MakeAnnotFont(fh);
        HGDIOBJ of = SelectObject(dc, f);
        const int oldBk = SetBkMode(dc, TRANSPARENT);
        const COLORREF oldFg = SetTextColor(dc, BadgeTextColor(an.color));
        RECT tr = { c.x - r, c.y - r, c.x + r + 1, c.y + r + 1 };
        DrawTextW(dc, buf, -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
        SetTextColor(dc, oldFg);
        SetBkMode(dc, oldBk);
        SelectObject(dc, of);
        DeleteObject(f);
        break;
    }
    case Tool::Text: {
        if (an.text.empty()) break;
        const POINT a = Tx(an.a, scale, offX, offY);
        const int h = std::max(8, (int)lround(an.size * scale));

        HFONT f = MakeAnnotFont(h);
        HGDIOBJ of = SelectObject(dc, f);
        const int oldBk = SetBkMode(dc, TRANSPARENT);
        const COLORREF oldFg = SetTextColor(dc, an.color);
        TextOutW(dc, a.x, a.y, an.text.c_str(), (int)an.text.size());
        SetTextColor(dc, oldFg);
        SetBkMode(dc, oldBk);
        SelectObject(dc, of);
        DeleteObject(f);
        break;
    }
    default:
        break;
    }
}

void DrawAnnot(HDC dc, const Annot& an, double scale, int offX, int offY)
{
    if (an.holes.empty()) {
        DrawAnnotCore(dc, an, scale, offX, offY);
        return;
    }

    // 消された箇所をクリップ領域から外してから描く。
    // こうすると図形の形はそのままに、当たった部分だけが欠ける。
    HRGN cut = nullptr;
    for (const Hole& h : an.holes) {
        const POINT c = Tx(h.c, scale, offX, offY);
        const int   r = std::max(1, (int)lround(h.r * scale));
        HRGN e = CreateEllipticRgn(c.x - r, c.y - r, c.x + r + 1, c.y + r + 1);
        if (!e) continue;
        if (!cut) { cut = e; continue; }
        CombineRgn(cut, cut, e, RGN_OR);
        DeleteObject(e);
    }
    if (!cut) {
        DrawAnnotCore(dc, an, scale, offX, offY);
        return;
    }

    SaveDC(dc);
    ExtSelectClipRgn(dc, cut, RGN_DIFF);
    DeleteObject(cut);
    DrawAnnotCore(dc, an, scale, offX, offY);
    RestoreDC(dc, -1);
}

HFONT MakeAnnotFont(int size)
{
    return CreateFontW(-std::max(8, size), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
}

void MeasureAnnotText(Annot& an)
{
    an.ext = { 0, 0 };
    if (an.tool != Tool::Text || an.text.empty()) return;

    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return;
    HFONT f = MakeAnnotFont(an.size);
    HGDIOBJ of = SelectObject(dc, f);

    SIZE s = {};
    GetTextExtentPoint32W(dc, an.text.c_str(), (int)an.text.size(), &s);
    an.ext = s;

    SelectObject(dc, of);
    DeleteObject(f);
    DeleteDC(dc);
}

// 幾何的な素の外接矩形
static RECT RawRect(const Annot& an)
{
    RECT r = { 0, 0, 0, 0 };

    if (an.tool == Tool::Text) {
        r.left   = an.a.x;
        r.top    = an.a.y;
        // 実測値があればそれを使う（無ければ概算）
        r.right  = an.a.x + (an.ext.cx > 0 ? an.ext.cx : (LONG)an.text.size() * an.size);
        r.bottom = an.a.y + (an.ext.cy > 0 ? an.ext.cy : an.size + an.size / 3);
        return r;
    }

    if (an.tool == Tool::Badge) {
        const int rad = BadgeRadius(an.width);
        r.left   = an.a.x - rad;
        r.top    = an.a.y - rad;
        r.right  = an.a.x + rad + 1;
        r.bottom = an.a.y + rad + 1;
        return r;
    }

    if (IsStrokeTool(an.tool)) {
        if (an.pts.empty()) return r;
        r.left = r.right = an.pts[0].x;
        r.top  = r.bottom = an.pts[0].y;
        for (const POINT& p : an.pts) {
            r.left   = std::min(r.left,   p.x);
            r.top    = std::min(r.top,    p.y);
            r.right  = std::max(r.right,  p.x);
            r.bottom = std::max(r.bottom, p.y);
        }
        return r;
    }

    r.left   = std::min(an.a.x, an.b.x);
    r.top    = std::min(an.a.y, an.b.y);
    r.right  = std::max(an.a.x, an.b.x);
    r.bottom = std::max(an.a.y, an.b.y);
    return r;
}

RECT AnnotBounds(const Annot& an)
{
    RECT r = RawRect(an);
    const int ew = EffectiveWidth(an.width, an.tool);
    const int m = (an.tool == Tool::Text) ? 12 : ew * 3 + 24;
    InflateRect(&r, m, m);
    return r;
}

RECT AnnotExtent(const Annot& an)
{
    RECT r = RawRect(an);
    if (an.tool == Tool::Text) {
        InflateRect(&r, 2, 2);
    } else {
        // 線幅の半分 + 矢じりのぶんだけ広げる
        const int ew = EffectiveWidth(an.width, an.tool);
        const int m = ew / 2 + 2 + (an.tool == Tool::Arrow ? (int)(ew * 2.3) : 0);
        InflateRect(&r, m, m);
    }
    return r;
}

// ---------------------------------------------------------------- 当たり判定

static double DistToSeg(POINT p, POINT a, POINT b)
{
    const double vx = (double)(b.x - a.x), vy = (double)(b.y - a.y);
    const double wx = (double)(p.x - a.x), wy = (double)(p.y - a.y);
    const double len2 = vx * vx + vy * vy;
    double t = (len2 > 0.0) ? (wx * vx + wy * vy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    const double dx = wx - t * vx, dy = wy - t * vy;
    return std::sqrt(dx * dx + dy * dy);
}

static bool InHoles(const Annot& an, POINT p)
{
    for (const Hole& h : an.holes) {
        const double dx = (double)(p.x - h.c.x), dy = (double)(p.y - h.c.y);
        if (std::sqrt(dx * dx + dy * dy) <= h.r) return true;
    }
    return false;
}

bool AnnotHitTest(const Annot& an, POINT p, double tol)
{
    // すでに消してある穴の中なら、そこには何も残っていない
    if (InHoles(an, p)) return false;

    const double r = tol + EffectiveWidth(an.width, an.tool) / 2.0 + 1.0;

    switch (an.tool) {
    case Tool::Pen:
    case Tool::Wipe:
    case Tool::Highlight: {
        if (an.pts.empty()) return false;
        if (an.pts.size() == 1) {
            const double dx = (double)(p.x - an.pts[0].x), dy = (double)(p.y - an.pts[0].y);
            return std::sqrt(dx * dx + dy * dy) <= r;
        }
        for (size_t i = 1; i < an.pts.size(); ++i)
            if (DistToSeg(p, an.pts[i - 1], an.pts[i]) <= r) return true;
        return false;
    }
    case Tool::Arrow:
        return DistToSeg(p, an.a, an.b) <= r;

    case Tool::Rect: {
        const RECT q = RawRect(an);
        const POINT c1 = { q.left,  q.top    };
        const POINT c2 = { q.right, q.top    };
        const POINT c3 = { q.right, q.bottom };
        const POINT c4 = { q.left,  q.bottom };
        return DistToSeg(p, c1, c2) <= r || DistToSeg(p, c2, c3) <= r
            || DistToSeg(p, c3, c4) <= r || DistToSeg(p, c4, c1) <= r;
    }
    case Tool::Ellipse:
    case Tool::Star: {
        const std::vector<POINT> o = ShapeOutline(an);
        if (o.size() < 3) return false;
        for (size_t i = 0; i < o.size(); ++i) {
            const POINT& a = o[i];
            const POINT& b = o[(i + 1) % o.size()];
            if (DistToSeg(p, a, b) <= r) return true;
        }
        return false;
    }
    case Tool::Badge: {
        const double dx = (double)(p.x - an.a.x), dy = (double)(p.y - an.a.y);
        return std::sqrt(dx * dx + dy * dy) <= BadgeRadius(an.width) + tol;
    }
    case Tool::Text: {
        RECT q = RawRect(an);
        InflateRect(&q, (int)tol, (int)tol);
        return PtInRect(&q, p) != FALSE;
    }
    default:
        return false;
    }
}

// 輪郭をたどって、まだ残っている部分があるか調べる。
// 全部が穴に入っていれば、その注釈はもう見えない。
bool AnnotErasedAway(const Annot& an)
{
    if (an.holes.empty() || IsStrokeTool(an.tool)) return false;

    // 線分上に点を撒く。1 点でも穴の外にあれば「まだ見えている」
    auto alive = [&an](POINT a, POINT b) {
        const double dx = (double)(b.x - a.x), dy = (double)(b.y - a.y);
        const int n = std::max(2, (int)(std::sqrt(dx * dx + dy * dy) / 3.0) + 1);
        for (int i = 0; i <= n; ++i) {
            const POINT p = { (LONG)lround(a.x + dx * i / n),
                              (LONG)lround(a.y + dy * i / n) };
            if (!InHoles(an, p)) return true;
        }
        return false;
    };

    switch (an.tool) {
    case Tool::Arrow:
        return !alive(an.a, an.b);

    case Tool::Rect: {
        const RECT q = RawRect(an);
        const POINT c1 = { q.left,  q.top    };
        const POINT c2 = { q.right, q.top    };
        const POINT c3 = { q.right, q.bottom };
        const POINT c4 = { q.left,  q.bottom };
        return !(alive(c1, c2) || alive(c2, c3) || alive(c3, c4) || alive(c4, c1));
    }
    case Tool::Ellipse:
    case Tool::Star: {
        const std::vector<POINT> o = ShapeOutline(an);
        if (o.size() < 3) return false;
        for (size_t i = 0; i < o.size(); ++i)
            if (alive(o[i], o[(i + 1) % o.size()])) return false;
        return true;
    }
    case Tool::Badge:
    case Tool::Text: {
        const RECT q = RawRect(an);
        for (int gy = 0; gy <= 4; ++gy)
            for (int gx = 0; gx <= 8; ++gx) {
                const POINT p = { q.left + (q.right - q.left) * gx / 8,
                                  q.top  + (q.bottom - q.top) * gy / 4 };
                if (!InHoles(an, p)) return false;
            }
        return true;
    }
    default:
        return false;
    }
}

bool AddHole(Annot& an, POINT center, double r)
{
    if (r < 1.0) return false;
    // 触れていない、あるいは既に開いた穴の中なら何もしない。
    // 後者のおかげで、同じ場所をなぞり続けても穴が際限なく増えない。
    if (!AnnotHitTest(an, center, r)) return false;
    an.holes.push_back({ center, (int)lround(r) });
    return true;
}

std::vector<Annot> EraseFromStroke(const Annot& an, POINT center, double r)
{
    std::vector<Annot> out;
    if (!IsStrokeTool(an.tool) || an.pts.empty()) {
        out.push_back(an);
        return out;
    }

    const double rr = r + EffectiveWidth(an.width, an.tool) / 2.0;
    std::vector<POINT> run;
    bool removedAny = false;

    auto flush = [&]() {
        if (run.empty()) return;
        Annot a = an;
        a.pts = run;
        out.push_back(a);
        run.clear();
    };

    for (const POINT& p : an.pts) {
        const double dx = (double)(p.x - center.x), dy = (double)(p.y - center.y);
        if (std::sqrt(dx * dx + dy * dy) <= rr) { removedAny = true; flush(); }
        else                                     run.push_back(p);
    }
    flush();

    if (!removedAny) {
        out.clear();
        out.push_back(an);
        return out;
    }

    // 消し残った 1 点だけの断片は見た目のゴミになるので落とす
    out.erase(std::remove_if(out.begin(), out.end(),
                             [](const Annot& a) { return a.pts.size() < 2; }),
              out.end());
    return out;
}
