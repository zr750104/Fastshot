#import "FSEditor.h"
#import "FSIcons.h"
#import "FSImageIO.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

// ---- レイアウト定数（Windows 版と同じ）-----------------------
static const CGFloat SB_H      = 26;   // ステータスバーの高さ
static const CGFloat BTN_W     = 52;
static const CGFloat BTN_H     = 52;
static const CGFloat BTN_PAD   = 4;
static const CGFloat CV_MARGIN = 12;   // 画像まわりの余白
static const CGFloat ICON      = 24;

static const CGFloat SW_SIZE = 24;     // 色見本
static const CGFloat SW_GAP  = 3;
static const CGFloat SEP_W   = 14;     // 群と群の間の区切り

static const CGFloat SLD_W   = 150;    // 太さスライダー
static const CGFloat SLD_PAD = 8;

static const int PEN_MIN = 1;
static const int PEN_MAX = 32;

// これ以上は縮めない（押せなくなるため）
static const CGFloat kToolbarMinScale = 0.5;

// 長押しで直線に補正する
static const NSTimeInterval kStraightenSec  = 0.6;
static const CGFloat        kStraightenMinPx = 12;

// 右ボタンドラッグ 1px あたりの倍率。右で拡大、左で縮小。
static const double kRZoomPerPx = 1.006;

// ツールバーに並べる順序
static const NSInteger kButtons[] = {
    FSBtnNew, FSBtnHand, FSBtnPen, FSBtnMark, FSBtnErase, FSBtnDel, FSBtnWipe,
    FSBtnArrow, FSBtnBox, FSBtnCircle, FSBtnStar, FSBtnText, FSBtnBadge, FSBtnFrame,
    FSBtnUndo, FSBtnRedo, FSBtnSave, FSBtnSaveAs, FSBtnCopy,
};
static const int kButtonCount = (int)(sizeof(kButtons) / sizeof(kButtons[0]));

// 等倍でツールバーが必要とする幅
static CGFloat ToolbarNaturalWidth(void)
{
    return BTN_PAD + kButtonCount * (BTN_W + BTN_PAD)
         + SEP_W + FSPaletteCount * (SW_SIZE + SW_GAP)
         + SEP_W + SLD_W + BTN_PAD;
}

static CGFloat ToolbarMinWidth(void)
{
    return ToolbarNaturalWidth() * kToolbarMinScale + 8;
}

@class FSToolbarView, FSCanvasView, FSStatusView;

// ---------------------------------------------------------------- 内部 API
//
// ビューから編集ウィンドウ本体を触るための入口。

@interface FSEditor () <NSWindowDelegate, NSTextFieldDelegate>

@property (nonatomic, strong) FSConfig *cfg;
@property (nonatomic, strong) NSImage *image;
@property (nonatomic) int imgW, imgH;              // 画素
@property (nonatomic) CGFloat pixelScale;          // 1 point あたりの画素数

@property (nonatomic) FSTool tool;
@property (nonatomic) CGFloat scale;               // 1 画像画素あたりの point 数
@property (nonatomic) BOOL showFrame;

@property (nonatomic, strong) NSMutableArray<FSAnnot *> *annots;
@property (nonatomic, strong) FSAnnot *cur;
@property (nonatomic) BOOL drawing;
@property (nonatomic) BOOL erasing;
@property (nonatomic) BOOL eraserOn;
@property (nonatomic) NSPoint eraserPt;            // キャンバス座標

@property (nonatomic, strong) FSToolbarView *toolbar;
@property (nonatomic, strong) FSCanvasView  *canvas;
@property (nonatomic, strong) FSStatusView  *statusView;
@property (nonatomic, strong) NSScrollView  *scrollView;

- (NSRect)sheetRect;
- (NSRect)outputRect;
- (NSRect)contentRect;
- (CGPoint)dispOffset;
- (CGPoint)imagePointFromCanvas:(NSPoint)p clamp:(BOOL)clamp;
- (NSPoint)canvasPointFromImage:(CGPoint)p;
- (BOOL)inSheet:(NSPoint)canvasPoint;

- (void)relayout;
- (void)refreshAll;
- (void)refreshToolbar;
- (void)setStatus:(NSString *)s;
- (NSString *)statusText;

- (void)onButton:(NSInteger)btnId;
- (void)syncClipboard;
- (void)pushHistory;
- (void)popHistory;
- (BOOL)canUndo;
- (BOOL)canRedo;
- (void)undo;
- (void)redo;

- (CGFloat)eraserRadius;
- (void)applyErase:(CGPoint)imagePoint;
- (int)nextBadgeNumber;
- (void)zoomAt:(NSPoint)clipPoint factor:(CGFloat)factor;
- (void)resetView;
- (void)beginTextAt:(NSPoint)canvasPoint;
- (void)commitText;
- (void)cancelText;
- (void)showContextMenuForEvent:(NSEvent *)event;

// ビューから呼ばれる描画と入力の受け口
- (void)drawCanvasDirtyRect:(NSRect)dirty;
- (void)canvasMouseDown:(NSPoint)p event:(NSEvent *)e;
- (void)canvasMouseDragged:(NSPoint)p event:(NSEvent *)e;
- (void)canvasMouseUp:(NSPoint)p event:(NSEvent *)e;
- (void)canvasMouseMoved:(NSPoint)p;
- (void)canvasMouseExited;
- (void)scrollTo:(NSPoint)origin;
- (void)escapePressed;
- (void)doSave;
- (void)doSaveAs;
- (void)doCopy;

@end

// ---------------------------------------------------------------- ツールバー

typedef struct {
    NSInteger id;
    NSRect    rc;
    BOOL      swatch;
    FSColor   color;
} FSTbBtn;

@interface FSToolbarView : NSView
@property (nonatomic, weak) FSEditor *editor;
@property (nonatomic, readonly) BOOL labels;
@property (nonatomic, readonly) CGFloat tbScale;
- (CGFloat)heightForWidth:(CGFloat)width;
- (void)rebuild;
@end

@implementation FSToolbarView {
    FSTbBtn  _btns[64];
    int      _btnCount;
    NSRect   _sliderCell;
    NSInteger _hover;
    BOOL     _sliderDrag;
    NSTrackingArea *_tracking;
}

- (BOOL)isFlipped { return YES; }

// macOS 14 から clipsToBounds の既定が NO になった。そのままだと drawRect に
// 自分より広い矩形が渡され、背景を塗った時点でウィンドウ全体を塗り潰してしまう
// （先に描かれた兄弟ビューが消える）。自前描画のビューでは必ず切り取る。
- (BOOL)clipsToBounds { return YES; }

- (CGFloat)heightForWidth:(CGFloat)width
{
    const CGFloat natural = ToolbarNaturalWidth();
    const CGFloat sc = (width >= natural) ? 1.0 : MAX(kToolbarMinScale, width / natural);
    return (sc >= 0.82) ? 62 : round(38 * MAX(0.75, sc));
}

- (void)rebuild
{
    const CGFloat w = self.bounds.size.width;
    const CGFloat natural = ToolbarNaturalWidth();
    _tbScale = (w >= natural) ? 1.0 : MAX(kToolbarMinScale, w / natural);
    _labels  = (_tbScale >= 0.82);        // 縮み過ぎたらラベルを省く

    const CGFloat tbH  = self.bounds.size.height;
    CGFloat (^S)(CGFloat) = ^CGFloat(CGFloat v) { return MAX(1, round(v * self->_tbScale)); };

    const CGFloat btnW = S(BTN_W);
    const CGFloat btnH = _labels ? S(BTN_H) : (tbH - 6);
    const CGFloat pad  = MAX(2, S(BTN_PAD));
    const CGFloat sep  = MAX(4, S(SEP_W));
    const CGFloat swSz = S(SW_SIZE);
    const CGFloat swGp = MAX(2, S(SW_GAP));
    const CGFloat sldW = S(SLD_W);

    _btnCount = 0;
    CGFloat x = pad;
    const CGFloat y = (tbH - btnH) / 2;
    for (int i = 0; i < kButtonCount; ++i) {
        FSTbBtn b = { kButtons[i], NSMakeRect(x, y, btnW, btnH), NO, {0, 0, 0} };
        _btns[_btnCount++] = b;
        x += btnW + pad;
    }

    x += sep;
    const CGFloat sy = (tbH - swSz) / 2;
    for (int i = 0; i < FSPaletteCount; ++i) {
        FSTbBtn b = { FSBtnSwatchBase + i, NSMakeRect(x, sy, swSz, swSz), YES, FSPaletteColor(i) };
        _btns[_btnCount++] = b;
        x += swSz + swGp;
    }

    x += sep;
    _sliderCell = NSMakeRect(x, y, sldW, btnH);
    FSTbBtn sl = { FSBtnWidth, _sliderCell, NO, {0, 0, 0} };
    _btns[_btnCount++] = sl;

    [self rebuildTooltips];
}

// ラベルを省いているときだけ、名前をツールチップで補う
- (void)rebuildTooltips
{
    [self removeAllToolTips];
    if (_labels) return;
    for (int i = 0; i < _btnCount; ++i) {
        NSString *label = FSBtnLabel(_btns[i].id);
        if (label) [self addToolTipRect:_btns[i].rc owner:label userData:NULL];
    }
}

- (void)updateTrackingAreas
{
    [super updateTrackingAreas];
    if (_tracking) [self removeTrackingArea:_tracking];
    _tracking = [[NSTrackingArea alloc] initWithRect:self.bounds
                                             options:NSTrackingMouseEnteredAndExited
                                                   | NSTrackingMouseMoved
                                                   | NSTrackingActiveInKeyWindow
                                                   | NSTrackingInVisibleRect
                                               owner:self userInfo:nil];
    [self addTrackingArea:_tracking];
}

- (NSInteger)hitButton:(NSPoint)p
{
    for (int i = 0; i < _btnCount; ++i)
        if (NSPointInRect(p, _btns[i].rc)) return _btns[i].id;
    return 0;
}

// ---- 描画 -----------------------------------------------------

- (void)drawRect:(NSRect)dirty
{
    [FSUiBg() setFill];
    NSRectFill(NSIntersectionRect(dirty, self.bounds));

    [FSUiBorder() setFill];
    NSRectFill(NSMakeRect(0, self.bounds.size.height - 1, self.bounds.size.width, 1));

    FSEditor *ed = self.editor;
    for (int i = 0; i < _btnCount; ++i) {
        const FSTbBtn b = _btns[i];
        if (!NSIntersectsRect(b.rc, dirty)) continue;

        if (b.swatch) {
            [self drawSwatch:b.rc color:b.color
                    selected:(ed && FSColorEqual(ed.cfg.penColor, b.color))
                     hovered:(_hover == b.id)];
            continue;
        }
        if (b.id == FSBtnWidth) {
            [self drawWidthSlider:b.rc hovered:(_hover == b.id || _sliderDrag)];
            continue;
        }
        [self drawButton:b];
    }
}

- (void)drawButton:(FSTbBtn)b
{
    FSEditor *ed = self.editor;
    const FSTool t = ed ? ed.tool : FSToolNone;
    const BOOL active =
        (b.id == FSBtnHand   && t == FSToolHand)        ||
        (b.id == FSBtnPen    && t == FSToolPen)         ||
        (b.id == FSBtnMark   && t == FSToolHighlight)   ||
        (b.id == FSBtnErase  && t == FSToolEraseStroke) ||
        (b.id == FSBtnDel    && t == FSToolEraseObject) ||
        (b.id == FSBtnWipe   && t == FSToolWipe)        ||
        (b.id == FSBtnArrow  && t == FSToolArrow)       ||
        (b.id == FSBtnBox    && t == FSToolRect)        ||
        (b.id == FSBtnCircle && t == FSToolEllipse)     ||
        (b.id == FSBtnStar   && t == FSToolStar)        ||
        (b.id == FSBtnText   && t == FSToolText)        ||
        (b.id == FSBtnBadge  && t == FSToolBadge)       ||
        (b.id == FSBtnFrame  && ed.showFrame);

    if (active) {
        [FSUiActive() setFill];
        NSRectFill(b.rc);
        [FSUiActiveEdge() setStroke];
        [NSBezierPath strokeRect:NSInsetRect(b.rc, 0.5, 0.5)];
    } else if (_hover == b.id) {
        [FSUiHover() setFill];
        NSRectFill(b.rc);
    }

    const CGFloat isz = MAX(12, round(ICON * _tbScale));
    const NSRect box = NSMakeRect(b.rc.origin.x + (b.rc.size.width - isz) / 2,
                                  _labels ? b.rc.origin.y + 5
                                          : b.rc.origin.y + (b.rc.size.height - isz) / 2,
                                  isz, isz);
    FSDrawIcon(b.id, box, FSUiText());

    if (!_labels) return;

    NSString *label = FSBtnLabel(b.id) ?: @"";
    NSDictionary *attrs = @{ NSFontAttributeName: [NSFont systemFontOfSize:10],
                             NSForegroundColorAttributeName: FSUiText() };
    const NSSize sz = [label sizeWithAttributes:attrs];
    [label drawAtPoint:NSMakePoint(NSMidX(b.rc) - sz.width / 2, b.rc.origin.y + 5 + isz + 1)
        withAttributes:attrs];
}

// 色見本ひとつ。選択中のものはリングで囲む。
- (void)drawSwatch:(NSRect)rc color:(FSColor)color selected:(BOOL)selected hovered:(BOOL)hovered
{
    NSRect r = rc;
    if (selected) {
        NSBezierPath *ring = [NSBezierPath bezierPathWithOvalInRect:NSInsetRect(r, 1, 1)];
        ring.lineWidth = 2;
        [FSUiActiveEdge() setStroke];
        [ring stroke];
        r = NSInsetRect(r, 4, 4);
    } else {
        r = NSInsetRect(r, hovered ? 2 : 3, hovered ? 2 : 3);
    }

    NSBezierPath *dot = [NSBezierPath bezierPathWithOvalInRect:r];
    [FSColorToNS(color) setFill];
    [dot fill];
    [FSRGB(130, 130, 130) setStroke];
    [dot stroke];
}

// 太さスライダーのセルを描く
- (void)drawWidthSlider:(NSRect)cell hovered:(BOOL)hovered
{
    FSEditor *ed = self.editor;
    const int value = ed ? ed.cfg.penWidth : 3;
    NSColor *penColor = ed ? FSColorToNS(ed.cfg.penColor) : [NSColor redColor];

    const CGFloat cellW = cell.size.width;
    const CGFloat pad   = MAX(4, cellW * SLD_PAD / SLD_W);
    const CGFloat track = MAX(30, cellW - pad * 2 - 40);
    const CGFloat trackY = _labels ? cell.origin.y + 16 : NSMidY(cell);
    const CGFloat tx0 = cell.origin.x + pad;
    const CGFloat tx1 = tx0 + track;

    [(hovered ? FSRGB(190, 190, 190) : FSRGB(205, 205, 205)) setFill];
    NSRectFill(NSMakeRect(tx0, trackY - 2, track, 4));

    const CGFloat t = (CGFloat)(value - PEN_MIN) / (CGFloat)(PEN_MAX - PEN_MIN);
    const CGFloat tx = tx0 + round(t * track);
    NSBezierPath *knob = [NSBezierPath bezierPathWithOvalInRect:
        NSMakeRect(tx - 7, trackY - 7, 14, 14)];
    [FSUiActiveEdge() setFill];
    [knob fill];
    [[NSColor whiteColor] setStroke];
    [knob stroke];

    // 実際の太さの見本（太すぎるとセルに収まらないので表示は頭打ちにする）
    NSBezierPath *sample = [NSBezierPath bezierPath];
    sample.lineWidth = MAX(1, MIN(value, 14));
    sample.lineCapStyle = NSLineCapStyleRound;
    [sample moveToPoint:NSMakePoint(tx1 + 16, trackY)];
    [sample lineToPoint:NSMakePoint(NSMaxX(cell) - 8, trackY)];
    [penColor setStroke];
    [sample stroke];

    if (!_labels) return;

    NSString *label = [NSString stringWithFormat:@"Width  %d px", value];
    NSDictionary *attrs = @{ NSFontAttributeName: [NSFont systemFontOfSize:10],
                             NSForegroundColorAttributeName: FSUiText() };
    const NSSize sz = [label sizeWithAttributes:attrs];
    [label drawAtPoint:NSMakePoint(NSMidX(cell) - sz.width / 2, cell.origin.y + 5 + ICON + 1)
        withAttributes:attrs];
}

// ---- 入力 -----------------------------------------------------

// クリック位置から太さを決める（段階を設けず連続的に動かす）
- (void)setPenWidthFromX:(CGFloat)x
{
    FSEditor *ed = self.editor;
    if (!ed) return;
    const CGFloat cellW = _sliderCell.size.width;
    const CGFloat pad   = MAX(4, cellW * SLD_PAD / SLD_W);
    const CGFloat track = MAX(30, cellW - pad * 2 - 40);
    const CGFloat tx0   = _sliderCell.origin.x + pad;
    const CGFloat t = FSClampF((x - tx0) / track, 0.0, 1.0);

    const int w = PEN_MIN + (int)round(t * (PEN_MAX - PEN_MIN));
    if (w == ed.cfg.penWidth) return;
    ed.cfg.penWidth = w;
    [self setNeedsDisplayInRect:_sliderCell];
}

- (void)mouseDown:(NSEvent *)e
{
    const NSPoint p = [self convertPoint:e.locationInWindow fromView:nil];
    const NSInteger id = [self hitButton:p];

    if (id == FSBtnWidth) {
        _sliderDrag = YES;
        [self setPenWidthFromX:p.x];
        return;
    }
    if (id) [self.editor onButton:id];
}

- (void)mouseDragged:(NSEvent *)e
{
    if (!_sliderDrag) return;
    [self setPenWidthFromX:[self convertPoint:e.locationInWindow fromView:nil].x];
}

- (void)mouseUp:(NSEvent *)e
{
    if (!_sliderDrag) return;
    _sliderDrag = NO;
    [self.editor.cfg save];      // 確定してから書き出す
    [self setNeedsDisplayInRect:_sliderCell];
}

- (void)mouseMoved:(NSEvent *)e
{
    const NSInteger id = [self hitButton:[self convertPoint:e.locationInWindow fromView:nil]];
    if (id == _hover) return;
    _hover = id;
    self.needsDisplay = YES;
}

- (void)mouseExited:(NSEvent *)e
{
    if (!_hover) return;
    _hover = 0;
    self.needsDisplay = YES;
}

@end

// ---------------------------------------------------------------- ステータスバー

@interface FSStatusView : NSView
@property (nonatomic, weak) FSEditor *editor;
@end

@implementation FSStatusView

- (BOOL)isFlipped { return YES; }
- (BOOL)clipsToBounds { return YES; }

- (void)drawRect:(NSRect)dirty
{
    [FSUiBg() setFill];
    NSRectFill(NSIntersectionRect(dirty, self.bounds));
    [FSUiBorder() setFill];
    NSRectFill(NSMakeRect(0, 0, self.bounds.size.width, 1));

    NSString *text = [self.editor statusText] ?: @"";
    NSMutableParagraphStyle *ps = [[NSMutableParagraphStyle alloc] init];
    ps.lineBreakMode = NSLineBreakByTruncatingTail;
    NSDictionary *attrs = @{ NSFontAttributeName: [NSFont systemFontOfSize:11],
                             NSForegroundColorAttributeName: FSUiSubText(),
                             NSParagraphStyleAttributeName: ps };
    const NSSize sz = [text sizeWithAttributes:attrs];
    [text drawInRect:NSMakeRect(10, (self.bounds.size.height - sz.height) / 2,
                                self.bounds.size.width - 20, sz.height)
      withAttributes:attrs];
}

@end

// ---------------------------------------------------------------- キャンバス

@interface FSCanvasView : NSView
@property (nonatomic, weak) FSEditor *editor;
@end

@implementation FSCanvasView {
    BOOL    _panning;
    NSPoint _panStart;       // ウィンドウ座標
    NSPoint _panOrigin;      // 開始時のスクロール位置

    BOOL    _rzooming;
    BOOL    _rzoomMoved;
    NSPoint _rzoomStart;     // クリップビュー座標
    CGFloat _rzoomBase;

    NSTrackingArea *_tracking;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)clipsToBounds { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }

- (void)drawRect:(NSRect)dirty
{
    [self.editor drawCanvasDirtyRect:NSIntersectionRect(dirty, self.bounds)];
}

- (void)updateTrackingAreas
{
    [super updateTrackingAreas];
    if (_tracking) [self removeTrackingArea:_tracking];
    _tracking = [[NSTrackingArea alloc] initWithRect:self.bounds
                                             options:NSTrackingMouseEnteredAndExited
                                                   | NSTrackingMouseMoved
                                                   | NSTrackingActiveInKeyWindow
                                                   | NSTrackingInVisibleRect
                                               owner:self userInfo:nil];
    [self addTrackingArea:_tracking];
}

- (void)resetCursorRects
{
    if (self.editor.tool == FSToolHand)
        [self addCursorRect:self.bounds cursor:[NSCursor openHandCursor]];
}

// ---- マウス ---------------------------------------------------

- (NSPoint)localPoint:(NSEvent *)e { return [self convertPoint:e.locationInWindow fromView:nil]; }

- (void)mouseDown:(NSEvent *)e
{
    [self.editor canvasMouseDown:[self localPoint:e] event:e];
}

- (void)mouseDragged:(NSEvent *)e
{
    [self.editor canvasMouseDragged:[self localPoint:e] event:e];
}

- (void)mouseUp:(NSEvent *)e
{
    [self.editor canvasMouseUp:[self localPoint:e] event:e];
}

- (void)mouseMoved:(NSEvent *)e
{
    [self.editor canvasMouseMoved:[self localPoint:e]];
}

- (void)mouseExited:(NSEvent *)e
{
    [self.editor canvasMouseExited];
}

// 中ボタンドラッグで表示位置を動かす
- (void)otherMouseDown:(NSEvent *)e
{
    _panning   = YES;
    _panStart  = e.locationInWindow;
    _panOrigin = self.enclosingScrollView.contentView.bounds.origin;
    [[NSCursor closedHandCursor] push];
}

- (void)otherMouseDragged:(NSEvent *)e
{
    if (!_panning) return;
    [self.editor scrollTo:NSMakePoint(_panOrigin.x - (e.locationInWindow.x - _panStart.x),
                                      _panOrigin.y + (e.locationInWindow.y - _panStart.y))];
}

- (void)otherMouseUp:(NSEvent *)e
{
    if (!_panning) return;
    _panning = NO;
    [NSCursor pop];
}

// 右ボタン: 横にドラッグで拡大縮小、動かさずに離せばメニュー
- (nullable NSMenu *)menuForEvent:(NSEvent *)event { return nil; }

- (void)rightMouseDown:(NSEvent *)e
{
    [self.editor cancelText];
    _rzoomStart = [self.enclosingScrollView.contentView convertPoint:e.locationInWindow fromView:nil];
    _rzoomMoved = NO;
    _rzooming   = YES;
    _rzoomBase  = self.editor.scale;
}

- (void)rightMouseDragged:(NSEvent *)e
{
    if (!_rzooming) return;
    const NSPoint p = [self.enclosingScrollView.contentView convertPoint:e.locationInWindow fromView:nil];
    // 少し動かすまでは何もしない。動かなければ離した時にメニューを出す。
    if (!_rzoomMoved) {
        if (fabs(p.x - _rzoomStart.x) < 5) return;
        _rzoomMoved = YES;
    }
    const CGFloat want = FSClampF(_rzoomBase * pow(kRZoomPerPx, p.x - _rzoomStart.x), 0.02, 8.0);
    if (self.editor.scale > 0 && want != self.editor.scale)
        [self.editor zoomAt:_rzoomStart factor:want / self.editor.scale];
}

- (void)rightMouseUp:(NSEvent *)e
{
    const BOOL zoomed = _rzooming && _rzoomMoved;
    _rzooming = NO;
    if (!zoomed) [self.editor showContextMenuForEvent:e];
}

// Command / Control + ホイールで拡大縮小、それ以外は通常のスクロール
- (void)scrollWheel:(NSEvent *)e
{
    const NSEventModifierFlags m = e.modifierFlags;
    if (m & (NSEventModifierFlagCommand | NSEventModifierFlagControl)) {
        const CGFloat delta = e.hasPreciseScrollingDeltas ? e.scrollingDeltaY / 6.0 : e.scrollingDeltaY;
        if (delta == 0) return;
        const NSPoint p = [self.enclosingScrollView.contentView convertPoint:e.locationInWindow fromView:nil];
        [self.editor zoomAt:p factor:(delta > 0 ? 1.15 : 1.0 / 1.15)];
        return;
    }
    [super scrollWheel:e];
}

// トラックパッドのピンチ
- (void)magnifyWithEvent:(NSEvent *)e
{
    const NSPoint p = [self.enclosingScrollView.contentView convertPoint:e.locationInWindow fromView:nil];
    [self.editor zoomAt:p factor:1.0 + e.magnification];
}

- (void)keyDown:(NSEvent *)e
{
    const unichar ch = e.charactersIgnoringModifiers.length
                     ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
    if (ch == 27) { [self.editor escapePressed]; return; }
    [super keyDown:e];
}

- (void)cancelOperation:(id)sender { [self.editor escapePressed]; }

@end

// ---------------------------------------------------------------- 中央寄せするクリップビュー

@interface FSCenteringClipView : NSClipView
@end

@implementation FSCenteringClipView

// 内容が収まるときは中央に置く（Windows 版と同じ見え方にする）
- (NSRect)constrainBoundsRect:(NSRect)proposed
{
    NSRect r = [super constrainBoundsRect:proposed];
    NSView *doc = self.documentView;
    if (!doc) return r;
    const NSSize d = doc.frame.size;
    if (d.width  < r.size.width)  r.origin.x = floor((d.width  - r.size.width)  / 2.0);
    if (d.height < r.size.height) r.origin.y = floor((d.height - r.size.height) / 2.0);
    return r;
}

@end

// ---------------------------------------------------------------- 編集ウィンドウ本体

@implementation FSEditor {
    NSMutableArray<NSArray<FSAnnot *> *> *_history;
    NSMutableArray<NSArray<FSAnnot *> *> *_redo;

    BOOL     _scaleReady;
    CGFloat  _pad;            // 画像の外側に描ける範囲（画像座標）
    CGFloat  _workMargin;     // 画像の外に見せておく作業用の余白

    NSString *_status;
    NSString *_savedPath;
    BOOL      _dirty;

    // 長押しによる直線補正
    NSTimer  *_straightenTimer;
    BOOL      _strokeStraight;
    CGPoint   _strokeStart;
    CGPoint   _strokeLast;

    BOOL      _eraseChanged;
    BOOL      _panningWithHand;
    NSPoint   _handStart;
    NSPoint   _handOrigin;

    NSTextField *_textField;
    NSPoint      _textCanvasPoint;

    NSPoint   _lastContentOrigin;   // 表示範囲が広がったときのずれ補正用
    BOOL      _hasContentOrigin;
}

// ---------------------------------------------------------------- 生成

- (instancetype)initWithConfig:(FSConfig *)cfg
{
    const CGFloat w = MAX(900, ToolbarMinWidth());
    NSWindow *win = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, w, 640)
                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                          | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                    backing:NSBackingStoreBuffered
                      defer:NO];
    win.title = @"FastShot";
    win.minSize = NSMakeSize(ToolbarMinWidth(), 320);
    win.releasedWhenClosed = NO;

    if (!(self = [super initWithWindow:win])) return nil;

    _cfg     = cfg;
    _annots  = [NSMutableArray array];
    _history = [NSMutableArray array];
    _redo    = [NSMutableArray array];
    _cur     = [[FSAnnot alloc] init];
    _scale   = 1.0;
    _pixelScale = 1.0;
    _pad     = 180;
    _workMargin = 40;
    _status  = @"";
    _savedPath = @"";

    win.delegate = self;
    [self buildViews];
    return self;
}

- (void)buildViews
{
    NSView *content = self.window.contentView;
    content.wantsLayer = YES;

    _toolbar = [[FSToolbarView alloc] initWithFrame:NSZeroRect];
    _toolbar.editor = self;
    [content addSubview:_toolbar];

    _scrollView = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    _scrollView.hasVerticalScroller   = YES;
    _scrollView.hasHorizontalScroller = YES;
    _scrollView.autohidesScrollers    = YES;
    _scrollView.drawsBackground       = YES;
    _scrollView.backgroundColor       = FSCanvasBg();
    _scrollView.contentView           = [[FSCenteringClipView alloc] initWithFrame:NSZeroRect];

    _canvas = [[FSCanvasView alloc] initWithFrame:NSMakeRect(0, 0, 10, 10)];
    _canvas.editor = self;
    _scrollView.documentView = _canvas;
    [content addSubview:_scrollView];

    _statusView = [[FSStatusView alloc] initWithFrame:NSZeroRect];
    _statusView.editor = self;
    [content addSubview:_statusView];
}

// ---------------------------------------------------------------- 画像の受け取り

- (void)openImage:(CGImageRef)image pointSize:(NSSize)pointSize
{
    if (!image) return;

    _imgW = (int)CGImageGetWidth(image);
    _imgH = (int)CGImageGetHeight(image);
    if (_imgW <= 0 || _imgH <= 0) return;

    _pixelScale = (pointSize.width > 0) ? (_imgW / pointSize.width) : 1.0;
    if (_pixelScale < 0.1) _pixelScale = 1.0;

    // NSImage の大きさは画素数に合わせる。こうすると 1 単位 = 1 画素になり、
    // Windows 版の「画像座標」の計算をそのまま使える。
    _image = [[NSImage alloc] initWithCGImage:image size:NSMakeSize(_imgW, _imgH)];

    // 画像の外側にも描けるようにする（大きさに応じて加減する）
    _pad        = FSClampF(MAX(_imgW, _imgH) / 2.0, 180, 900);
    _workMargin = FSClampF(MAX(_imgW, _imgH) / 12.0, 40, 120);

    [_annots removeAllObjects];
    [_history removeAllObjects];
    [_redo removeAllObjects];
    _cur = [[FSAnnot alloc] init];
    _drawing = NO;
    _erasing = NO;
    _eraserOn = NO;
    _scaleReady = NO;              // このキャプチャに合わせて倍率を決め直す
    _hasContentOrigin = NO;
    _tool = FSToolPen;             // 開いた直後からそのまま描き始められるようにする
    _savedPath = @"";
    _showFrame = NO;
    _dirty = NO;
    _status = @"";

    [self placeWindowForImage];
    [self relayout];
    [self updateTitle];

    [self.window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
    [self.window makeFirstResponder:_canvas];

    // 撮った直後からすぐ貼り付けられるようにする。
    // 保存もこの時点で行う（確定操作を待たない = 撮り逃しが起きない）。
    [self syncClipboard];
    if (_cfg.autoSave) {
        [self doSave];
    } else if (_cfg.liveCopy) {
        [self setStatus:@"Copied to clipboard — ready to paste"];
    }
}

- (void)placeWindowForImage
{
    NSScreen *screen = [self screenUnderMouse];
    const NSRect work = screen.visibleFrame;

    // 画像は画素、ウィンドウは point。見た目の大きさを合わせる。
    const CGFloat pw = _imgW / _pixelScale;
    const CGFloat ph = _imgH / _pixelScale;
    const CGFloat margin = _workMargin / _pixelScale;

    const CGFloat minW = ToolbarMinWidth();
    CGFloat clientW = FSClampF(pw + CV_MARGIN * 2, minW, MAX(minW, work.size.width * 0.92));
    CGFloat clientH = FSClampF(62 + ph + margin * 2 + CV_MARGIN * 2 + SB_H,
                               320, work.size.height * 0.92);

    NSRect frame = [self.window frameRectForContentRect:NSMakeRect(0, 0, clientW, clientH)];

    // 複数開いたときに重ならないよう少しずつずらす
    static int cascade = 0;
    const CGFloat off = (cascade++ % 6) * 28;

    frame.origin.x = NSMinX(work) + (work.size.width  - frame.size.width)  / 2 + off;
    frame.origin.y = NSMinY(work) + (work.size.height - frame.size.height) / 2 - off;
    if (NSMaxX(frame) > NSMaxX(work)) frame.origin.x = NSMaxX(work) - frame.size.width;
    if (NSMinY(frame) < NSMinY(work)) frame.origin.y = NSMinY(work);

    [self.window setFrame:frame display:NO];
}

- (NSScreen *)screenUnderMouse
{
    const NSPoint p = [NSEvent mouseLocation];
    for (NSScreen *s in [NSScreen screens])
        if (NSPointInRect(p, s.frame)) return s;
    return [NSScreen mainScreen] ?: [NSScreen screens].firstObject;
}

- (void)updateTitle
{
    NSString *title = @"FastShot";
    if (_savedPath.length) {
        title = [title stringByAppendingFormat:@" — %@", _savedPath.lastPathComponent];
    } else if (_imgW > 0) {
        title = [title stringByAppendingFormat:@" — %d × %d", _imgW, _imgH];
    }
    self.window.title = title;
}

// ---------------------------------------------------------------- 座標と範囲

- (NSRect)sheetRect
{
    return FSRectLTRB(-_pad, -_pad, _imgW + _pad, _imgH + _pad);
}

// 出力画像の範囲。何も描かなければ切り抜きそのまま、
// 枠外に描いた場合はその分だけ広がる。
- (NSRect)outputRect
{
    NSRect out = NSMakeRect(0, 0, _imgW, _imgH);
    for (FSAnnot *an in _annots) {
        if (an.tool == FSToolWipe) continue;   // 白く塗るだけなので広げる意味がない
        out = FSUnion(out, FSAnnotExtent(an));
    }
    // 描いている最中も広がりが見えるようにする
    if (_drawing && _cur.tool != FSToolWipe) out = FSUnion(out, FSAnnotExtent(_cur));

    out = NSIntersectionRect(out, [self sheetRect]);
    if (out.size.width <= 0 || out.size.height <= 0) out = NSMakeRect(0, 0, _imgW, _imgH);

    // 目一杯はみ出して描かれた場合の保険
    if (out.size.width * out.size.height > 64.0 * 1024 * 1024) out = NSMakeRect(0, 0, _imgW, _imgH);
    return NSIntegralRect(out);
}

// 表示とスクロールの対象。描いたものに応じて必要な分だけ広がる。
- (NSRect)contentRect
{
    NSRect r = FSInflate([self outputRect], _workMargin, _workMargin);
    return NSIntegralRect(NSIntersectionRect(r, [self sheetRect]));
}

// 画像座標 (0,0) がキャンバス上のどこに来るか
- (CGPoint)dispOffset
{
    const NSRect cr = [self contentRect];
    return CGPointMake(-FSMinX(cr) * _scale, -FSMinY(cr) * _scale);
}

- (CGPoint)imagePointFromCanvas:(NSPoint)p clamp:(BOOL)clamp
{
    const CGPoint d = [self dispOffset];
    CGPoint ip = CGPointMake(round((p.x - d.x) / _scale), round((p.y - d.y) / _scale));
    if (clamp) {
        const NSRect s = [self sheetRect];
        ip.x = FSClampF(ip.x, FSMinX(s), FSMaxX(s));
        ip.y = FSClampF(ip.y, FSMinY(s), FSMaxY(s));
    }
    return ip;
}

- (NSPoint)canvasPointFromImage:(CGPoint)p
{
    const CGPoint d = [self dispOffset];
    return NSMakePoint(round(p.x * _scale) + d.x, round(p.y * _scale) + d.y);
}

- (NSRect)canvasRectFromImage:(NSRect)r
{
    const NSPoint tl = [self canvasPointFromImage:CGPointMake(FSMinX(r), FSMinY(r))];
    const NSPoint br = [self canvasPointFromImage:CGPointMake(FSMaxX(r), FSMaxY(r))];
    return FSRectLTRB(tl.x, tl.y, br.x, br.y);
}

// 描ける場所か。画像の外側でも、描画可能範囲なら許可する。
- (BOOL)inSheet:(NSPoint)canvasPoint
{
    const CGPoint ip = [self imagePointFromCanvas:canvasPoint clamp:NO];
    const NSRect s = [self sheetRect];
    return ip.x >= FSMinX(s) && ip.x <= FSMaxX(s) && ip.y >= FSMinY(s) && ip.y <= FSMaxY(s);
}

- (void)invalidateImageRect:(NSRect)imgRect
{
    [_canvas setNeedsDisplayInRect:FSInflate([self canvasRectFromImage:imgRect], 6, 6)];
}

// ---------------------------------------------------------------- レイアウト

- (void)relayout
{
    NSView *content = self.window.contentView;
    const NSRect rc = content.bounds;
    if (rc.size.width <= 0 || rc.size.height <= 0) return;

    const CGFloat tbH = [_toolbar heightForWidth:rc.size.width];

    _toolbar.frame = NSMakeRect(0, rc.size.height - tbH, rc.size.width, tbH);
    [_toolbar rebuild];
    _toolbar.needsDisplay = YES;

    _statusView.frame = NSMakeRect(0, 0, rc.size.width, SB_H);
    _statusView.needsDisplay = YES;

    _scrollView.frame = NSMakeRect(0, SB_H, rc.size.width, MAX(0, rc.size.height - tbH - SB_H));

    if (_imgW <= 0) return;

    const NSSize clip = _scrollView.contentSize;
    const NSRect cr = [self contentRect];

    // 倍率は最初に一度だけ決める。以後はウィンドウを変えても保持する。
    if (!_scaleReady && clip.width > 0 && clip.height > 0) {
        const CGFloat sx = (clip.width  - CV_MARGIN * 2) / MAX(1.0, cr.size.width);
        const CGFloat sy = (clip.height - CV_MARGIN * 2) / MAX(1.0, cr.size.height);
        // 元の画面での大きさ（1/pixelScale）を超えて拡大はしない
        _scale = MIN(1.0 / _pixelScale, MIN(sx, sy));
        if (_scale < 0.02) _scale = 0.02;
        _scaleReady = YES;
    }

    const NSSize docSize = NSMakeSize(MAX(1, round(cr.size.width  * _scale)),
                                      MAX(1, round(cr.size.height * _scale)));

    // 表示範囲が左や上に広がったぶんだけスクロール位置をずらし、
    // 見えているものが動かないようにする。
    NSPoint shift = NSZeroPoint;
    if (_hasContentOrigin) {
        shift.x = (_lastContentOrigin.x - FSMinX(cr)) * _scale;
        shift.y = (_lastContentOrigin.y - FSMinY(cr)) * _scale;
    }
    _lastContentOrigin = NSMakePoint(FSMinX(cr), FSMinY(cr));
    _hasContentOrigin = YES;

    if (!NSEqualSizes(_canvas.frame.size, docSize))
        [_canvas setFrameSize:docSize];

    if (shift.x != 0 || shift.y != 0) {
        const NSPoint o = _scrollView.contentView.bounds.origin;
        [self scrollTo:NSMakePoint(o.x + shift.x, o.y + shift.y)];
    }
}

- (void)scrollTo:(NSPoint)origin
{
    [_scrollView.contentView scrollToPoint:
        [_scrollView.contentView constrainBoundsRect:
            NSMakeRect(origin.x, origin.y,
                       _scrollView.contentView.bounds.size.width,
                       _scrollView.contentView.bounds.size.height)].origin];
    [_scrollView reflectScrolledClipView:_scrollView.contentView];
}

- (void)refreshAll
{
    _canvas.needsDisplay = YES;
    _toolbar.needsDisplay = YES;
    _statusView.needsDisplay = YES;
}

- (void)refreshToolbar { _toolbar.needsDisplay = YES; }

- (void)windowDidResize:(NSNotification *)n
{
    [self relayout];
    [self refreshAll];
}

// ---------------------------------------------------------------- 描画

- (void)drawCanvasDirtyRect:(NSRect)dirty
{
    [FSCanvasBg() setFill];
    NSRectFill(dirty);

    if (!_image) return;

    const NSRect out = [self outputRect];
    const BOOL expanded = (FSMinX(out) < 0 || FSMinY(out) < 0 ||
                           FSMaxX(out) > _imgW || FSMaxY(out) > _imgH);

    const NSRect outC = [self canvasRectFromImage:out];
    const CGPoint d = [self dispOffset];
    const NSRect imgC = NSMakeRect(d.x, d.y, _imgW * _scale, _imgH * _scale);

    // 出力に含まれる範囲だけを白で塗る。
    // 枠外に何も描いていなければ画像と同じ大きさなので、白は見えない。
    if (expanded) {
        [[NSColor whiteColor] setFill];
        NSRectFill(outC);
    }

    [_image drawInRect:imgC fromRect:NSZeroRect operation:NSCompositingOperationSourceOver
              fraction:1.0 respectFlipped:YES hints:@{
        NSImageHintInterpolation: @(_scale < 1.0 ? NSImageInterpolationHigh
                                                 : NSImageInterpolationNone) }];

    if (expanded) {
        // 広がったときだけ、元のキャプチャ範囲を破線で示す
        NSBezierPath *dash = [NSBezierPath bezierPathWithRect:NSInsetRect(imgC, -0.5, -0.5)];
        const CGFloat pattern[] = { 3, 3 };
        [dash setLineDash:pattern count:2 phase:0];
        [FSRGB(160, 160, 160) setStroke];
        [dash stroke];
    }

    // 出力される範囲の外枠
    [FSRGB(48, 48, 48) setStroke];
    [NSBezierPath strokeRect:NSInsetRect(outC, 0.5, 0.5)];

    // 注釈は描画可能範囲の内側だけに描く
    [NSGraphicsContext saveGraphicsState];
    NSRectClip(NSIntersectionRect([self canvasRectFromImage:[self sheetRect]], self.canvas.bounds));
    for (FSAnnot *an in _annots) FSDrawAnnot(an, _scale, d.x, d.y);
    if (_drawing) FSDrawAnnot(_cur, _scale, d.x, d.y);
    [self drawFrameAtScale:_scale offX:d.x offY:d.y];
    [NSGraphicsContext restoreGraphicsState];

    // 消しゴムの当たり範囲
    if (_eraserOn) {
        const CGFloat r = MAX(3, round([self eraserRadius] * _scale));
        NSBezierPath *outer = [NSBezierPath bezierPathWithOvalInRect:
            NSMakeRect(_eraserPt.x - r, _eraserPt.y - r, r * 2, r * 2)];
        [[NSColor whiteColor] setStroke];
        [outer stroke];
        NSBezierPath *inner = [NSBezierPath bezierPathWithOvalInRect:
            NSMakeRect(_eraserPt.x - r + 1, _eraserPt.y - r + 1, (r - 1) * 2, (r - 1) * 2)];
        [FSRGB(40, 40, 40) setStroke];
        [inner stroke];
    }
}

// 出力画像のふちに枠を描く。色と太さはパレットとスライダーに従う。
- (void)drawFrameAtScale:(CGFloat)scale offX:(CGFloat)offX offY:(CGFloat)offY
{
    if (!_showFrame) return;

    const CGFloat w = MAX(1, round(MAX(1, _cfg.penWidth) * scale));
    const NSRect o = [self outputRect];
    NSRect r = FSRectLTRB(round(FSMinX(o) * scale) + offX, round(FSMinY(o) * scale) + offY,
                          round(FSMaxX(o) * scale) + offX, round(FSMaxY(o) * scale) + offY);
    // 線は中心から左右に太るので、半分ぶん内側に寄せる
    r = FSInflate(r, -(w + 1) / 2.0, -(w + 1) / 2.0);
    if (r.size.width <= 0 || r.size.height <= 0) return;

    NSBezierPath *p = [NSBezierPath bezierPathWithRect:r];
    p.lineWidth = w;
    [FSColorToNS(_cfg.penColor) setStroke];
    [p stroke];
}

// ---------------------------------------------------------------- ステータス

- (void)setStatus:(NSString *)s
{
    _status = s ?: @"";
    _statusView.needsDisplay = YES;
}

- (NSString *)statusText
{
    if (_status.length) return _status;
    if (_imgW <= 0) return @"";

    const NSRect out = [self outputRect];
    const int ow = (int)out.size.width, oh = (int)out.size.height;
    const int zoom = (int)round(_scale * _pixelScale * 100);

    if (ow != _imgW || oh != _imgH) {
        return [NSString stringWithFormat:
            @"%d × %d px  (capture %d × %d + outside)   %d%%      "
            @"⌘wheel: zoom   ⌘0: fit   ⌘Z: undo", ow, oh, _imgW, _imgH, zoom];
    }
    return [NSString stringWithFormat:
        @"%d × %d px   %d%%      ⌘wheel: zoom   ⌘0: fit   ⌘S: save   ⇧⌘S: save as",
        _imgW, _imgH, zoom];
}

// ---------------------------------------------------------------- ツールバー操作

- (void)onButton:(NSInteger)btnId
{
    switch (btnId) {
    case FSBtnNew:
        if (self.onNewCapture) self.onNewCapture(self);
        return;
    case FSBtnHand:   _tool = (_tool == FSToolHand)        ? FSToolNone : FSToolHand;        break;
    case FSBtnPen:    _tool = (_tool == FSToolPen)         ? FSToolNone : FSToolPen;         break;
    case FSBtnMark:   _tool = (_tool == FSToolHighlight)   ? FSToolNone : FSToolHighlight;   break;
    case FSBtnErase:  _tool = (_tool == FSToolEraseStroke) ? FSToolNone : FSToolEraseStroke; break;
    case FSBtnDel:    _tool = (_tool == FSToolEraseObject) ? FSToolNone : FSToolEraseObject; break;
    case FSBtnWipe:   _tool = (_tool == FSToolWipe)        ? FSToolNone : FSToolWipe;        break;
    case FSBtnArrow:  _tool = (_tool == FSToolArrow)       ? FSToolNone : FSToolArrow;       break;
    case FSBtnBox:    _tool = (_tool == FSToolRect)        ? FSToolNone : FSToolRect;        break;
    case FSBtnCircle: _tool = (_tool == FSToolEllipse)     ? FSToolNone : FSToolEllipse;     break;
    case FSBtnStar:   _tool = (_tool == FSToolStar)        ? FSToolNone : FSToolStar;        break;
    case FSBtnText:   _tool = (_tool == FSToolText)        ? FSToolNone : FSToolText;        break;
    case FSBtnBadge:  _tool = (_tool == FSToolBadge)       ? FSToolNone : FSToolBadge;       break;
    case FSBtnFrame:
        _showFrame = !_showFrame;
        _dirty = YES;
        _canvas.needsDisplay = YES;
        [self syncClipboard];
        [self setStatus:_showFrame ? @"Frame on" : @"Frame off"];
        break;
    case FSBtnUndo:   [self undo];   return;
    case FSBtnRedo:   [self redo];   return;
    case FSBtnSave:   [self doSave]; return;
    case FSBtnSaveAs: [self doSaveAs]; return;
    case FSBtnCopy:   [self doCopy]; return;
    case FSBtnFit:    [self resetView]; return;
    case FSBtnZoom100: {
        const NSRect vis = _scrollView.contentView.bounds;
        const NSPoint c = NSMakePoint(vis.size.width / 2, vis.size.height / 2);
        // 「原寸」＝ 元の画面で見えていた大きさ
        if (_scale > 0) [self zoomAt:c factor:(1.0 / _pixelScale) / _scale];
        return;
    }
    default:
        if (btnId >= FSBtnSwatchBase && btnId < FSBtnSwatchBase + FSPaletteCount) {
            _cfg.penColor = FSPaletteColor((int)(btnId - FSBtnSwatchBase));
            [_cfg save];
            break;
        }
        return;
    }

    [_canvas.window invalidateCursorRectsForView:_canvas];
    _toolbar.needsDisplay = YES;
}

// 右クリックメニュー。ツールバーと同じ項目をその場で選べるようにする。
- (void)showContextMenuForEvent:(NSEvent *)event
{
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"FastShot"];
    menu.autoenablesItems = NO;

    void (^add)(NSInteger, NSString *, BOOL, BOOL) =
        ^(NSInteger btnId, NSString *title, BOOL checked, BOOL enabled) {
        NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:title
                                                    action:@selector(contextMenuAction:)
                                             keyEquivalent:@""];
        it.target = self;
        it.tag = btnId;
        it.state = checked ? NSControlStateValueOn : NSControlStateValueOff;
        it.enabled = enabled;
        [menu addItem:it];
    };

    add(FSBtnHand,   @"Hand",         _tool == FSToolHand,      YES);
    add(FSBtnPen,    @"Pen",          _tool == FSToolPen,       YES);
    add(FSBtnMark,   @"Marker",       _tool == FSToolHighlight, YES);
    add(FSBtnArrow,  @"Arrow",        _tool == FSToolArrow,     YES);
    add(FSBtnBox,    @"Box",          _tool == FSToolRect,      YES);
    add(FSBtnCircle, @"Circle",       _tool == FSToolEllipse,   YES);
    add(FSBtnStar,   @"Star",         _tool == FSToolStar,      YES);
    add(FSBtnText,   @"Text",         _tool == FSToolText,      YES);
    add(FSBtnBadge,  @"Number badge", _tool == FSToolBadge,     YES);
    [menu addItem:[NSMenuItem separatorItem]];
    add(FSBtnErase,  @"Eraser",     _tool == FSToolEraseStroke, YES);
    add(FSBtnDel,    @"Delete",     _tool == FSToolEraseObject, YES);
    add(FSBtnWipe,   @"Wipe image", _tool == FSToolWipe,        YES);
    [menu addItem:[NSMenuItem separatorItem]];

    NSMenu *colors = [[NSMenu alloc] initWithTitle:@"Color"];
    colors.autoenablesItems = NO;
    for (int i = 0; i < FSPaletteCount; ++i) {
        NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:FSPaletteName(i)
                                                    action:@selector(contextMenuAction:)
                                             keyEquivalent:@""];
        it.target = self;
        it.tag = FSBtnSwatchBase + i;
        it.state = FSColorEqual(_cfg.penColor, FSPaletteColor(i))
                 ? NSControlStateValueOn : NSControlStateValueOff;
        [colors addItem:it];
    }
    NSMenuItem *colorItem = [[NSMenuItem alloc] initWithTitle:@"Color" action:nil keyEquivalent:@""];
    colorItem.submenu = colors;
    [menu addItem:colorItem];

    add(FSBtnFrame, @"Frame around the image", _showFrame, YES);
    add(FSBtnUndo,  @"Undo", NO, [self canUndo]);
    add(FSBtnRedo,  @"Redo", NO, [self canRedo]);
    [menu addItem:[NSMenuItem separatorItem]];
    add(FSBtnZoom100, @"Actual size",     NO, YES);
    add(FSBtnFit,     @"Fit to window",   NO, YES);
    [menu addItem:[NSMenuItem separatorItem]];
    add(FSBtnNew,    @"New capture", NO, YES);
    add(FSBtnCopy,   @"Copy",        NO, YES);
    add(FSBtnSave,   @"Save",        NO, YES);
    add(FSBtnSaveAs, @"Save As…",    NO, YES);

    [NSMenu popUpContextMenu:menu withEvent:event forView:_canvas];
}

- (void)contextMenuAction:(NSMenuItem *)sender
{
    [self onButton:sender.tag];
}

// ---------------------------------------------------------------- 出力

// 注釈まで焼き込んだ 1 枚を作る
- (CGImageRef)newOutputImage CF_RETURNS_RETAINED
{
    if (!_image) return NULL;

    const NSRect r = [self outputRect];
    const size_t w = (size_t)r.size.width;
    const size_t h = (size_t)r.size.height;
    if (w == 0 || h == 0) return NULL;

    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(NULL, w, h, 8, 0, cs,
                                             kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGColorSpaceRelease(cs);
    if (!ctx) return NULL;

    // 画面と同じコード（左上原点・y 下向き）で描けるようにする。
    // flipped:YES は「もう反転してある」と伝えるだけで座標系は変えないので、
    // 実際の反転はここで自分でかける。文字が上下逆さまになるのを防ぐには両方要る。
    CGContextTranslateCTM(ctx, 0, h);
    CGContextScaleCTM(ctx, 1, -1);
    NSGraphicsContext *g = [NSGraphicsContext graphicsContextWithCGContext:ctx flipped:YES];
    [NSGraphicsContext saveGraphicsState];
    [NSGraphicsContext setCurrentContext:g];

    // 枠外に広がった部分は白で埋める
    [[NSColor whiteColor] setFill];
    NSRectFill(NSMakeRect(0, 0, w, h));

    // 画像座標 -> 出力座標のオフセット
    const CGFloat offX = -FSMinX(r);
    const CGFloat offY = -FSMinY(r);

    [_image drawInRect:NSMakeRect(offX, offY, _imgW, _imgH)
              fromRect:NSZeroRect operation:NSCompositingOperationSourceOver
              fraction:1.0 respectFlipped:YES hints:nil];

    for (FSAnnot *an in _annots) FSDrawAnnot(an, 1.0, offX, offY);
    [self drawFrameAtScale:1.0 offX:offX offY:offY];

    [NSGraphicsContext restoreGraphicsState];

    CGImageRef out = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    return out;
}

- (void)syncClipboard
{
    if (!_cfg.liveCopy) return;
    CGImageRef img = [self newOutputImage];
    if (!img) return;
    const BOOL ok = FSCopyImageToPasteboard(img);
    CGImageRelease(img);
    if (ok) [self setStatus:@"Copied to clipboard — ready to paste"];
}

- (void)doCopy
{
    CGImageRef img = [self newOutputImage];
    if (!img) return;
    const BOOL ok = FSCopyImageToPasteboard(img);
    CGImageRelease(img);
    [self setStatus:ok ? @"Copied to clipboard" : @"Failed to copy"];
}

- (BOOL)writePng:(NSString *)path
{
    CGImageRef img = [self newOutputImage];
    if (!img) {
        [self setStatus:@"Save failed: could not build the image"];
        return NO;
    }
    NSError *err = nil;
    const BOOL ok = FSSavePng(img, path, &err);
    CGImageRelease(img);

    if (ok) {
        _savedPath = path;
        _dirty = NO;
        [self setStatus:[@"Saved: " stringByAppendingString:path]];
        [self updateTitle];
    } else {
        [self setStatus:[NSString stringWithFormat:@"Save failed: %@ (%@)", path,
                         err.localizedDescription ?: @"unknown"]];
    }
    return ok;
}

// 上書き保存。まだ保存していなければ日時の名前で新規保存する。
- (void)doSave
{
    if (_savedPath.length) { [self writePng:_savedPath]; return; }

    if (!_cfg.saveDir.length) {
        [self setStatus:@"Save failed: no output folder is configured (set it from the menu bar)"];
        return;
    }
    if (!FSEnsureDirectory(_cfg.saveDir)) {
        [self setStatus:[@"Save failed: cannot create folder " stringByAppendingString:_cfg.saveDir]];
        return;
    }
    [self writePng:FSMakeTimestampPath(_cfg.saveDir)];
}

// 名前をつけて保存
- (void)doSaveAs
{
    NSSavePanel *panel = [NSSavePanel savePanel];
    panel.title = @"Save screenshot as";
    panel.allowedContentTypes = @[ UTTypePNG ];

    NSString *dir = _cfg.saveDir;
    NSString *name;
    if (_savedPath.length) {
        dir  = _savedPath.stringByDeletingLastPathComponent;
        name = _savedPath.lastPathComponent;
    } else {
        name = dir.length ? FSMakeTimestampPath(dir).lastPathComponent : @"screenshot.png";
    }
    panel.nameFieldStringValue = name;
    if (dir.length && FSEnsureDirectory(dir))
        panel.directoryURL = [NSURL fileURLWithPath:dir];

    [panel beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        if (r == NSModalResponseOK && panel.URL.path.length) [self writePng:panel.URL.path];
        else [self setStatus:@"Save As cancelled"];
    }];
}

// ---------------------------------------------------------------- 履歴

- (void)pushHistory
{
    NSMutableArray *snapshot = [NSMutableArray arrayWithCapacity:_annots.count];
    for (FSAnnot *a in _annots) [snapshot addObject:[a copy]];
    [_history addObject:snapshot];
    if (_history.count > 40) [_history removeObjectAtIndex:0];
    [_redo removeAllObjects];   // 新しい操作をしたら、やり直せる先は無くなる
}

- (void)popHistory
{
    if (_history.count) [_history removeLastObject];
}

- (BOOL)canUndo { return _history.count > 0; }
- (BOOL)canRedo { return _redo.count > 0; }

- (void)undo
{
    if (!_history.count) return;
    [_redo addObject:[_annots copy]];
    _annots = [_history.lastObject mutableCopy];
    [_history removeLastObject];
    _dirty = YES;
    [self relayout];                 // 表示範囲が縮むことがある
    [self refreshAll];
    [self syncClipboard];
}

- (void)redo
{
    if (!_redo.count) return;
    [_history addObject:[_annots copy]];
    _annots = [_redo.lastObject mutableCopy];
    [_redo removeLastObject];
    _dirty = YES;
    [self relayout];
    [self refreshAll];
    [self syncClipboard];
}

// 次に置く番号。今ある番号の最大値の次にするので、
// 取り消しや消しゴムで抜けが出ても自然に振り直される。
- (int)nextBadgeNumber
{
    int n = 0;
    for (FSAnnot *a in _annots)
        if (a.tool == FSToolBadge) n = MAX(n, a.num);
    return n + 1;
}

// ---------------------------------------------------------------- 消しゴム

- (CGFloat)eraserRadius
{
    return MAX(8.0, _cfg.penWidth * 2.0);
}

- (void)applyErase:(CGPoint)ip
{
    const CGFloat r = [self eraserRadius];
    BOOL changed = NO;

    if (_tool == FSToolEraseObject) {
        // 手前にあるものから 1 つだけ消す
        for (NSInteger i = (NSInteger)_annots.count - 1; i >= 0; --i) {
            if (FSAnnotHitTest(_annots[i], ip, r)) {
                [_annots removeObjectAtIndex:i];
                changed = YES;
                break;
            }
        }
    } else {
        NSMutableArray<FSAnnot *> *next = [NSMutableArray arrayWithCapacity:_annots.count];
        for (FSAnnot *a in _annots) {
            if (FSIsStrokeTool(a.tool)) {
                NSArray<FSAnnot *> *parts = FSEraseFromStroke(a, ip, r);
                if (parts.count != 1 || parts[0].pts.count != a.pts.count) changed = YES;
                [next addObjectsFromArray:parts];
            } else {
                // 図形やテキストは形を保ったまま、当たった部分に穴を開ける
                FSAnnot *b = [a copy];
                if (FSAddHole(b, ip, r)) {
                    changed = YES;
                    // 消し切ったものは残さない（余白が広がったままになるため）
                    if (!FSAnnotErasedAway(b)) [next addObject:b];
                } else {
                    [next addObject:a];
                }
            }
        }
        if (changed) _annots = next;
    }

    if (changed) {
        _dirty = YES;
        _eraseChanged = YES;
        _canvas.needsDisplay = YES;
    }
}

- (void)invalidateEraserCursor
{
    if (!_eraserOn) return;
    const CGFloat r = round([self eraserRadius] * _scale) + 3;
    [_canvas setNeedsDisplayInRect:NSMakeRect(_eraserPt.x - r, _eraserPt.y - r, r * 2, r * 2)];
}

// ---------------------------------------------------------------- 拡大縮小

- (void)zoomAt:(NSPoint)clipPoint factor:(CGFloat)factor
{
    if (!_image || _scale <= 0) return;

    const CGFloat old = _scale;
    const CGFloat ns = FSClampF(old * factor, 0.02, 8.0);
    if (ns == old) return;

    // カーソルの下にある画像の位置を控える
    const NSPoint origin = _scrollView.contentView.bounds.origin;
    const NSPoint canvasPt = NSMakePoint(origin.x + clipPoint.x, origin.y + clipPoint.y);
    const CGPoint ip = [self imagePointFromCanvas:canvasPt clamp:NO];

    _scale = ns;
    _scaleReady = YES;
    [self relayout];

    // その点がカーソル位置に来るようスクロール量を決める
    const NSPoint newCanvasPt = [self canvasPointFromImage:ip];
    [self scrollTo:NSMakePoint(newCanvasPt.x - clipPoint.x, newCanvasPt.y - clipPoint.y)];

    [self setStatus:[NSString stringWithFormat:@"Zoom %d%%    (⌘0: fit to window)",
                     (int)round(ns * _pixelScale * 100)]];
    [self refreshAll];
}

- (void)resetView
{
    _scaleReady = NO;   // 次の relayout でウィンドウに合わせ直す
    [self relayout];
    [self scrollTo:NSZeroPoint];
    _status = @"";
    [self refreshAll];
}

// ---------------------------------------------------------------- テキスト入力

- (void)beginTextAt:(NSPoint)canvasPoint
{
    [self cancelText];

    _textCanvasPoint = canvasPoint;
    const CGFloat h = MAX(18, round(_cfg.textSize * _scale)) + 12;
    const CGFloat sheetRight = FSMaxX([self canvasRectFromImage:[self sheetRect]]);
    const CGFloat w = FSClampF(sheetRight - canvasPoint.x, 140, 420);

    _textField = [[NSTextField alloc] initWithFrame:
        NSMakeRect(canvasPoint.x, canvasPoint.y, w, h)];
    _textField.font = FSAnnotFont(MAX(10, (int)round(_cfg.textSize * _scale)));
    _textField.delegate = self;
    _textField.bezeled = YES;
    _textField.drawsBackground = YES;
    [_canvas addSubview:_textField];
    [self.window makeFirstResponder:_textField];
    [self setStatus:@"Type the text, then press Enter"];
}

- (void)commitText
{
    if (!_textField) return;

    NSString *text = _textField.stringValue;
    [_textField removeFromSuperview];
    _textField = nil;
    [self.window makeFirstResponder:_canvas];

    if (!text.length) {
        [self refreshAll];
        return;
    }

    [self pushHistory];
    FSAnnot *an = [[FSAnnot alloc] init];
    an.tool  = FSToolText;
    an.a     = [self imagePointFromCanvas:NSMakePoint(_textCanvasPoint.x + 3, _textCanvasPoint.y + 3)
                                    clamp:YES];
    an.b     = an.a;
    an.color = _cfg.penColor;
    an.width = _cfg.penWidth;
    an.size  = _cfg.textSize;
    an.text  = text;
    FSMeasureAnnotText(an);      // 出力範囲を正確に出すため実寸を測っておく
    [_annots addObject:an];
    _dirty = YES;

    [self relayout];             // 文字の分だけ表示範囲を広げる
    [self refreshAll];
    [self syncClipboard];
}

- (void)cancelText
{
    if (!_textField) return;
    [_textField removeFromSuperview];
    _textField = nil;
    [self.window makeFirstResponder:_canvas];
    [self refreshAll];
}

- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView
            doCommandBySelector:(SEL)command
{
    if (command == @selector(insertNewline:))   { [self commitText]; return YES; }
    if (command == @selector(cancelOperation:)) { [self cancelText]; return YES; }
    return NO;
}

// ---------------------------------------------------------------- キャンバスの入力

- (void)canvasMouseDown:(NSPoint)p event:(NSEvent *)e
{
    if (_textField) { [self commitText]; return; }

    // 手のひら: 左ドラッグで表示位置を動かす（中ボタンと同じ動き）
    if (_tool == FSToolHand) {
        _panningWithHand = YES;
        _handStart  = e.locationInWindow;
        _handOrigin = _scrollView.contentView.bounds.origin;
        [[NSCursor closedHandCursor] push];
        return;
    }

    // 消しゴム
    if (FSIsEraser(_tool) && [self inSheet:p]) {
        [self pushHistory];
        _erasing = YES;
        _eraseChanged = NO;
        [self applyErase:[self imagePointFromCanvas:p clamp:YES]];
        return;
    }

    // 番号バッジは押した場所に置くだけ
    if (_tool == FSToolBadge && [self inSheet:p]) {
        [self pushHistory];
        FSAnnot *an = [[FSAnnot alloc] init];
        an.tool  = FSToolBadge;
        an.a     = [self imagePointFromCanvas:p clamp:YES];
        an.b     = an.a;
        an.color = _cfg.penColor;
        an.width = _cfg.penWidth;
        an.num   = [self nextBadgeNumber];
        [_annots addObject:an];
        _dirty = YES;
        [self relayout];                // 枠外に置いた分だけ広がる
        [self refreshAll];
        [self syncClipboard];
        return;
    }

    // 画像の外側の余白にも描ける
    if (_tool == FSToolNone || ![self inSheet:p]) return;

    if (_tool == FSToolText) { [self beginTextAt:p]; return; }

    [self pushHistory];
    _cur = [[FSAnnot alloc] init];
    _cur.tool = _tool;
    // 消しゴム（Wipe）はパレットの色ではなく、常に画像の外と同じ白で塗る
    _cur.color = (_tool == FSToolWipe) ? FSWipeColor() : _cfg.penColor;
    _cur.width = _cfg.penWidth;
    _cur.size  = _cfg.textSize;

    const CGPoint ip = [self imagePointFromCanvas:p clamp:YES];
    _cur.a = ip;
    _cur.b = ip;
    if (FSIsStrokeTool(_tool)) {
        [_cur addPoint:ip];
        // 長押しで直線に補正するための計測を始める
        _strokeStraight = NO;
        _strokeStart = ip;
        _strokeLast  = ip;
        [self restartStraightenTimer];
    }
    _drawing = YES;
}

- (void)canvasMouseDragged:(NSPoint)p event:(NSEvent *)e
{
    if (_panningWithHand) {
        [self scrollTo:NSMakePoint(_handOrigin.x - (e.locationInWindow.x - _handStart.x),
                                   _handOrigin.y + (e.locationInWindow.y - _handStart.y))];
        return;
    }

    if (_erasing) {
        [self updateEraserCursorAt:p];
        [self applyErase:[self imagePointFromCanvas:p clamp:YES]];
        return;
    }

    if (!_drawing) return;

    const CGPoint ip = [self imagePointFromCanvas:p clamp:YES];

    // 画像の外にはみ出したら白地が広がるので、キャンバス全体を描き直す
    const NSRect ext = FSAnnotExtent(_cur);
    const BOOL outside = (FSMinX(ext) < 0 || FSMinY(ext) < 0 ||
                          FSMaxX(ext) > _imgW || FSMaxY(ext) > _imgH);

    if (FSIsStrokeTool(_cur.tool)) {
        // 直線に補正済みなら終点だけを動かす
        if (_strokeStraight) {
            _strokeLast = ip;
            [_cur.pts removeAllObjects];
            [_cur addPoint:_strokeStart];
            [_cur addPoint:ip];
            _canvas.needsDisplay = YES;
            return;
        }

        const CGPoint last = _cur.pts.count ? [_cur lastPoint] : ip;
        const CGFloat dx = ip.x - last.x, dy = ip.y - last.y;
        if (dx * dx + dy * dy < 2) return;

        _strokeLast = ip;
        [self restartStraightenTimer];   // 動いたので「静止」の計測をやり直す
        [_cur addPoint:ip];

        if (outside) {
            _canvas.needsDisplay = YES;
        } else {
            const NSPoint c1 = [self canvasPointFromImage:last];
            const NSPoint c2 = [self canvasPointFromImage:ip];
            const CGFloat m = round(_cur.width * _scale) + 8;
            [_canvas setNeedsDisplayInRect:
                FSInflate(FSRectLTRB(MIN(c1.x, c2.x), MIN(c1.y, c2.y),
                                     MAX(c1.x, c2.x), MAX(c1.y, c2.y)), m, m)];
        }
        return;
    }

    const NSRect oldB = FSAnnotBounds(_cur);
    _cur.b = ip;
    const NSRect newB = FSAnnotBounds(_cur);
    if (outside) _canvas.needsDisplay = YES;
    else         [self invalidateImageRect:FSUnion(oldB, newB)];
}

- (void)canvasMouseUp:(NSPoint)p event:(NSEvent *)e
{
    if (_panningWithHand) {
        _panningWithHand = NO;
        [NSCursor pop];
        return;
    }

    if (_erasing) {
        _erasing = NO;
        if (_eraseChanged) {
            [self relayout];             // 消した分だけ表示範囲が縮む
            [self refreshAll];
            [self syncClipboard];
        } else {
            [self popHistory];           // 何も消えなかったので履歴も戻す
        }
        return;
    }

    if (!_drawing) return;
    [self stopStraightenTimer];
    _drawing = NO;
    _strokeStraight = NO;

    BOOL added;
    if (FSIsStrokeTool(_cur.tool)) {
        added = _cur.pts.count > 0;
    } else {
        const CGFloat dx = _cur.b.x - _cur.a.x, dy = _cur.b.y - _cur.a.y;
        added = (dx * dx + dy * dy >= 9);
    }

    if (added) {
        [_annots addObject:_cur];
        _dirty = YES;
    } else {
        [self popHistory];               // 何も足さなかったので履歴も戻す
    }
    _cur = [[FSAnnot alloc] init];

    [self relayout];                     // 描いた分だけ表示範囲を広げる
    [self refreshAll];
    if (added) [self syncClipboard];
}

- (void)canvasMouseMoved:(NSPoint)p
{
    if (!FSIsEraser(_tool)) {
        if (_eraserOn) { [self invalidateEraserCursor]; _eraserOn = NO; }
        return;
    }
    [self updateEraserCursorAt:p];
}

- (void)updateEraserCursorAt:(NSPoint)p
{
    [self invalidateEraserCursor];
    _eraserOn = [self inSheet:p];
    _eraserPt = p;
    [self invalidateEraserCursor];
}

- (void)canvasMouseExited
{
    if (!_eraserOn) return;
    [self invalidateEraserCursor];
    _eraserOn = NO;
}

- (void)escapePressed
{
    if (_textField) { [self cancelText]; return; }
    if (_tool != FSToolNone) {
        _tool = FSToolNone;
        _toolbar.needsDisplay = YES;
        return;
    }
    [self.window performClose:nil];
}

// ---- 長押しで直線に補正 ---------------------------------------

- (void)restartStraightenTimer
{
    [self stopStraightenTimer];
    _straightenTimer = [NSTimer scheduledTimerWithTimeInterval:kStraightenSec
                                                        target:self
                                                      selector:@selector(straightenStroke:)
                                                      userInfo:nil repeats:NO];
}

- (void)stopStraightenTimer
{
    [_straightenTimer invalidate];
    _straightenTimer = nil;
}

// 描いている途中の軌跡を、始点から現在位置までの直線に置き換える
- (void)straightenStroke:(NSTimer *)t
{
    _straightenTimer = nil;
    if (!_drawing || !FSIsStrokeTool(_cur.tool) || _strokeStraight) return;

    const CGFloat dx = _strokeLast.x - _strokeStart.x;
    const CGFloat dy = _strokeLast.y - _strokeStart.y;
    if (dx * dx + dy * dy < kStraightenMinPx * kStraightenMinPx) return;

    _strokeStraight = YES;
    [_cur.pts removeAllObjects];
    [_cur addPoint:_strokeStart];
    [_cur addPoint:_strokeLast];

    _canvas.needsDisplay = YES;
    [self setStatus:@"Straightened — drag to adjust, release to place"];
}

// ---------------------------------------------------------------- メニュー（アプリ本体から届く）

// ⌘C。テキスト入力中は入力欄が先に受け取るので、文字のコピーを邪魔しない。
- (IBAction)copy:(id)sender        { [self doCopy]; }

- (IBAction)fsUndo:(id)sender      { [self undo]; }
- (IBAction)fsRedo:(id)sender      { [self redo]; }
- (IBAction)fsCopy:(id)sender      { [self doCopy]; }
- (IBAction)fsSave:(id)sender      { [self doSave]; }
- (IBAction)fsSaveAs:(id)sender    { [self doSaveAs]; }
- (IBAction)fsFit:(id)sender       { [self resetView]; }
- (IBAction)fsActualSize:(id)sender { [self onButton:FSBtnZoom100]; }
- (IBAction)fsZoomIn:(id)sender
{
    const NSRect vis = _scrollView.contentView.bounds;
    [self zoomAt:NSMakePoint(vis.size.width / 2, vis.size.height / 2) factor:1.25];
}
- (IBAction)fsZoomOut:(id)sender
{
    const NSRect vis = _scrollView.contentView.bounds;
    [self zoomAt:NSMakePoint(vis.size.width / 2, vis.size.height / 2) factor:1.0 / 1.25];
}
- (IBAction)fsNewCapture:(id)sender
{
    if (self.onNewCapture) self.onNewCapture(self);
}

- (BOOL)validateMenuItem:(NSMenuItem *)item
{
    if (item.action == @selector(fsUndo:)) return [self canUndo];
    if (item.action == @selector(fsRedo:)) return [self canRedo];
    return YES;
}

// ---------------------------------------------------------------- 終了

- (BOOL)windowShouldClose:(NSWindow *)sender
{
    [self cancelText];
    // 閉じる前に未保存の変更を書き出す
    if (_dirty && _cfg.autoSave) {
        [self doSave];
        if (_savedPath.length && self.onAutoSaved) self.onAutoSaved(_savedPath);
    }
    // 閉じるときにクリップボードへ入れておく設定
    if (_cfg.autoCopy && !_cfg.liveCopy) [self doCopy];
    return YES;
}

- (void)windowWillClose:(NSNotification *)n
{
    [self stopStraightenTimer];
    if (self.onClosed) self.onClosed(self);
}

@end
