#import "FSOverlay.h"
#import "FSIcons.h"

@class FSOverlayView;

// ---------------------------------------------------------------- ウィンドウ

@interface FSOverlayWindow : NSWindow
@end

@implementation FSOverlayWindow
// 常駐アプリ（メニューバーのみ）でもキー入力を受け取れるようにする
- (BOOL)canBecomeKeyWindow { return YES; }
- (BOOL)canBecomeMainWindow { return NO; }
@end

// ---------------------------------------------------------------- ビュー

@protocol FSOverlayHost <NSObject>
- (NSRect)selectionRect;                 // グローバル座標
- (BOOL)hasSelection;
- (FSOverlayMode)mode;
- (NSArray<NSValue *> *)freePath;        // グローバル座標
- (void)viewMouseDownAt:(NSPoint)global;
- (void)viewMouseDraggedTo:(NSPoint)global;
- (void)viewMouseUpAt:(NSPoint)global;
- (void)viewCancel;
- (void)viewCommit;
- (void)viewToggleMode:(FSOverlayMode)mode;
@end

@interface FSOverlayView : NSView
@property (nonatomic, weak) id<FSOverlayHost> host;
@property (nonatomic, strong) NSImage *shot;    // このモニタの絵（大きさは point）
@property (nonatomic) NSRect screenFrame;       // グローバル座標
@end

@implementation FSOverlayView

- (BOOL)isFlipped { return NO; }        // 画面と同じ左下原点で扱う

// macOS 14 から clipsToBounds の既定が NO になり、drawRect には自分より広い
// 矩形が渡されることがある。塗りがビューの外へはみ出さないように切り取る。
- (BOOL)clipsToBounds { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { return YES; }

- (void)resetCursorRects
{
    [self addCursorRect:self.bounds cursor:FSCrosshairCursor()];
}

// グローバル座標 -> このビューの座標
- (NSPoint)toLocal:(NSPoint)g
{
    return NSMakePoint(g.x - _screenFrame.origin.x, g.y - _screenFrame.origin.y);
}

- (NSRect)toLocalRect:(NSRect)g
{
    return NSMakeRect(g.origin.x - _screenFrame.origin.x,
                      g.origin.y - _screenFrame.origin.y,
                      g.size.width, g.size.height);
}

- (void)drawRect:(NSRect)rawDirty
{
    const NSRect dirty = NSIntersectionRect(rawDirty, self.bounds);
    if (NSIsEmptyRect(dirty)) return;

    // 1) 撮っておいた画面を敷く
    [_shot drawInRect:dirty fromRect:dirty operation:NSCompositingOperationCopy fraction:1.0];

    // 2) 全体を暗くする
    [[NSColor colorWithWhite:0 alpha:kFSDimAlpha] setFill];
    NSRectFillUsingOperation(dirty, NSCompositingOperationSourceOver);

    if (self.host.mode == FSOverlayModeFree) {
        // なぞっている線だけを描く。囲んだ内側を明るくすると
        // 線を伸ばすたびに画面全体を描き直すことになり、追従が鈍るため。
        NSArray<NSValue *> *path = self.host.freePath;
        if (path.count) [self drawFreePath:path];
        else            [self drawHint];
        return;
    }

    if (!self.host.hasSelection) {
        [self drawHint];
        return;
    }

    // 3) 選択範囲だけ元の明るさに戻す
    const NSRect sel = [self toLocalRect:self.host.selectionRect];
    const NSRect hit = NSIntersectionRect(sel, dirty);
    if (!NSIsEmptyRect(hit)) {
        [_shot drawInRect:hit fromRect:hit operation:NSCompositingOperationCopy fraction:1.0];
    }

    [self drawSelectionFrame:sel];
    [self drawSizeLabel:sel];
}

- (void)drawSelectionFrame:(NSRect)sel
{
    NSBezierPath *p = [NSBezierPath bezierPathWithRect:NSInsetRect(sel, -1, -1)];
    p.lineWidth = 2;
    [FSAccentColor setStroke];
    [p stroke];
}

- (void)drawFreePath:(NSArray<NSValue *> *)path
{
    NSBezierPath *p = [NSBezierPath bezierPath];
    p.lineWidth     = 2;
    p.lineCapStyle  = NSLineCapStyleRound;
    p.lineJoinStyle = NSLineJoinStyleRound;

    for (NSUInteger i = 0; i < path.count; ++i) {
        const NSPoint q = [self toLocal:path[i].pointValue];
        if (i == 0) [p moveToPoint:q]; else [p lineToPoint:q];
    }
    [FSAccentColor setStroke];
    if (path.count >= 2) [p stroke];

    // 始点を示す丸。ここへ戻ってくれば閉じる。
    const NSPoint first = [self toLocal:path[0].pointValue];
    [FSAccentColor setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(first.x - 4, first.y - 4, 9, 9)] fill];
}

- (NSDictionary *)labelAttrs
{
    return @{ NSFontAttributeName: [NSFont systemFontOfSize:13],
              NSForegroundColorAttributeName: FSBarTextColor };
}

- (void)drawBox:(NSRect)box text:(NSString *)text rounded:(BOOL)rounded
{
    NSBezierPath *bg = rounded
        ? [NSBezierPath bezierPathWithRoundedRect:box xRadius:8 yRadius:8]
        : [NSBezierPath bezierPathWithRect:box];
    [FSBarBackColor setFill];
    [bg fill];

    NSDictionary *attrs = [self labelAttrs];
    const NSSize sz = [text sizeWithAttributes:attrs];
    [text drawAtPoint:NSMakePoint(NSMidX(box) - sz.width / 2, NSMidY(box) - sz.height / 2)
       withAttributes:attrs];
}

- (void)drawHint
{
    // カーソルのあるモニタにだけ出す
    const NSPoint mouse = [NSEvent mouseLocation];
    if (!NSPointInRect(mouse, _screenFrame)) return;

    NSString *msg = (self.host.mode == FSOverlayModeFree)
        ? @"Freehand — draw around what you want      Tab: rectangle      Esc: cancel"
        : @"Rectangle — drag to select an area      Tab: freehand      Esc: cancel";

    const NSSize sz = [msg sizeWithAttributes:[self labelAttrs]];
    const NSRect box = NSMakeRect(NSMidX(self.bounds) - (sz.width + 40) / 2,
                                  NSMidY(self.bounds) - (sz.height + 22) / 2,
                                  sz.width + 40, sz.height + 22);
    [self drawBox:box text:msg rounded:YES];
}

- (void)drawSizeLabel:(NSRect)sel
{
    NSString *text = [NSString stringWithFormat:@"%d × %d",
                      (int)round(sel.size.width), (int)round(sel.size.height)];
    const NSSize sz = [text sizeWithAttributes:[self labelAttrs]];
    const CGFloat w = sz.width + 16, h = sz.height + 8;

    // 選択範囲の上に出す。画面の上端に当たるときは内側へ回り込ませる。
    NSRect box = NSMakeRect(NSMinX(sel), NSMaxY(sel) + 6, w, h);
    if (NSMaxY(box) > NSMaxY(self.bounds)) box.origin.y = NSMaxY(sel) - h - 6;
    box.origin.x = FSClampF(box.origin.x, NSMinX(self.bounds), NSMaxX(self.bounds) - w);

    [self drawBox:box text:text rounded:NO];
}

// ---- 入力 -----------------------------------------------------
// ドラッグ中は最初に押したウィンドウへ届き続けるので、
// 画面をまたいだ選択もそのまま扱える。座標は常にグローバルで持つ。

- (void)mouseDown:(NSEvent *)e      { [self.host viewMouseDownAt:[NSEvent mouseLocation]]; }
- (void)mouseDragged:(NSEvent *)e   { [self.host viewMouseDraggedTo:[NSEvent mouseLocation]]; }
- (void)mouseUp:(NSEvent *)e        { [self.host viewMouseUpAt:[NSEvent mouseLocation]]; }
- (void)rightMouseDown:(NSEvent *)e { [self.host viewCancel]; }

- (void)keyDown:(NSEvent *)e
{
    const unichar ch = e.charactersIgnoringModifiers.length
                     ? [e.charactersIgnoringModifiers characterAtIndex:0] : 0;
    switch (ch) {
    case 27:                      // Esc
        [self.host viewCancel];
        return;
    case '\r': case 3:            // Enter
        [self.host viewCommit];
        return;
    case '\t':
        [self.host viewToggleMode:(self.host.mode == FSOverlayModeRect)
                                  ? FSOverlayModeFree : FSOverlayModeRect];
        return;
    case 'f': case 'F':
        [self.host viewToggleMode:FSOverlayModeFree];
        return;
    case 'r': case 'R':
        [self.host viewToggleMode:FSOverlayModeRect];
        return;
    default:
        return;   // それ以外は無視（ビープを鳴らさない）
    }
}

@end

// ---------------------------------------------------------------- コントローラ

@interface FSOverlay () <FSOverlayHost>
@end

@implementation FSOverlay {
    FSCapture *_capture;
    NSMutableArray<FSOverlayWindow *> *_windows;
    NSMutableArray<FSOverlayView *>   *_views;

    FSOverlayMode _mode;
    BOOL    _dragging;
    BOOL    _hasSel;
    NSPoint _anchor;      // グローバル座標
    NSRect  _sel;         // グローバル座標
    NSMutableArray<NSValue *> *_path;
    BOOL    _visible;
}

- (instancetype)initWithCapture:(FSCapture *)capture
{
    if (!(self = [super init])) return nil;
    _capture = capture;
    _windows = [NSMutableArray array];
    _views   = [NSMutableArray array];
    _path    = [NSMutableArray array];
    [[NSNotificationCenter defaultCenter] addObserver:self selector:@selector(appResignedActive:)
                                                 name:NSApplicationDidResignActiveNotification
                                               object:nil];
    return self;
}

- (void)dealloc
{
    [[NSNotificationCenter defaultCenter] removeObserver:self];
}

- (BOOL)visible { return _visible; }

// 他のアプリへ移ったら中止する（Windows 版の WM_KILLFOCUS と同じ扱い）
- (void)appResignedActive:(NSNotification *)n
{
    if (_visible) [self cancel];
}

- (void)beginWithMode:(FSOverlayMode)mode
{
    if (_visible) return;
    if (![_capture captureAllDisplays]) return;

    _mode     = mode;      // 呼び出しごとに決める。前回の選択は引き継がない。
    _hasSel   = NO;
    _dragging = NO;
    _sel      = NSZeroRect;
    [_path removeAllObjects];

    [self buildWindows];
    if (!_windows.count) return;

    _visible = YES;
    [NSApp activateIgnoringOtherApps:YES];
    [_windows.firstObject makeKeyAndOrderFront:nil];
    for (FSOverlayWindow *w in _windows) [w orderFrontRegardless];
}

- (void)buildWindows
{
    [self teardownWindows];

    for (FSDisplayShot *shot in _capture.shots) {
        if (!shot.image) continue;

        NSImage *img = [[NSImage alloc] initWithCGImage:shot.image size:shot.frame.size];

        FSOverlayWindow *win = [[FSOverlayWindow alloc]
            initWithContentRect:shot.frame
                      styleMask:NSWindowStyleMaskBorderless
                        backing:NSBackingStoreBuffered
                          defer:NO];
        win.opaque          = YES;
        win.hasShadow       = NO;
        win.level           = NSScreenSaverWindowLevel;   // メニューバーや Dock よりも上
        win.backgroundColor = [NSColor blackColor];
        win.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces
                               | NSWindowCollectionBehaviorStationary
                               | NSWindowCollectionBehaviorFullScreenAuxiliary
                               | NSWindowCollectionBehaviorIgnoresCycle;
        win.releasedWhenClosed = NO;

        FSOverlayView *view = [[FSOverlayView alloc] initWithFrame:
            NSMakeRect(0, 0, shot.frame.size.width, shot.frame.size.height)];
        view.host        = self;
        view.shot        = img;
        view.screenFrame = shot.frame;

        win.contentView = view;
        [win setFrame:shot.frame display:NO];

        [_windows addObject:win];
        [_views addObject:view];
    }
}

- (void)teardownWindows
{
    for (FSOverlayWindow *w in _windows) [w orderOut:nil];
    [_windows removeAllObjects];
    [_views removeAllObjects];
}

- (void)hideNotifyingCancel:(BOOL)notify
{
    const BOOL was = _visible;
    _visible  = NO;
    _dragging = NO;
    [self teardownWindows];
    if (was && notify && self.onCancelled) self.onCancelled();
}

- (void)cancel { [self hideNotifyingCancel:YES]; }

// ---- 再描画 ---------------------------------------------------

- (void)invalidateAll
{
    for (FSOverlayView *v in _views) v.needsDisplay = YES;
}

// 変わったところだけ描き直す。4K を何枚つないでも選択枠が追従するように。
- (void)invalidateGlobalRect:(NSRect)g
{
    const NSRect r = FSInflate(g, 90, 90);
    for (FSOverlayView *v in _views) {
        const NSRect local = NSMakeRect(r.origin.x - v.screenFrame.origin.x,
                                        r.origin.y - v.screenFrame.origin.y,
                                        r.size.width, r.size.height);
        [v setNeedsDisplayInRect:NSIntersectionRect(local, v.bounds)];
    }
}

// ---- FSOverlayHost --------------------------------------------

- (NSRect)selectionRect { return _sel; }
- (BOOL)hasSelection { return _hasSel; }
- (FSOverlayMode)mode { return _mode; }
- (NSArray<NSValue *> *)freePath { return _path; }

- (void)viewMouseDownAt:(NSPoint)g
{
    if (_mode == FSOverlayModeFree) {
        [_path removeAllObjects];
        [_path addObject:[NSValue valueWithPoint:g]];
        _dragging = YES;
        [self invalidateAll];
        return;
    }
    _anchor   = g;
    _sel      = NSMakeRect(g.x, g.y, 0, 0);
    _hasSel   = YES;
    _dragging = YES;
    [self invalidateAll];
}

- (void)viewMouseDraggedTo:(NSPoint)g
{
    if (!_dragging) return;

    if (_mode == FSOverlayModeFree) {
        if (!_path.count) return;
        const NSPoint last = _path.lastObject.pointValue;
        if (NSEqualPoints(last, g)) return;
        [_path addObject:[NSValue valueWithPoint:g]];
        // 増えた線の周りだけ描き直す
        [self invalidateGlobalRect:FSRectLTRB(MIN(last.x, g.x) - 6, MIN(last.y, g.y) - 6,
                                              MAX(last.x, g.x) + 6, MAX(last.y, g.y) + 6)];
        return;
    }

    const NSRect old = _sel;
    _sel = FSRectLTRB(MIN(_anchor.x, g.x), MIN(_anchor.y, g.y),
                      MAX(_anchor.x, g.x), MAX(_anchor.y, g.y));
    _sel = NSIntersectionRect(_sel, _capture.virtualFrame);
    [self invalidateGlobalRect:FSUnion(old, _sel)];
}

- (void)viewMouseUpAt:(NSPoint)g
{
    if (!_dragging) return;
    _dragging = NO;

    if (_mode == FSOverlayModeFree) {
        const NSRect bb = [self pathBounds];
        if (_path.count < 3 || bb.size.width < 4 || bb.size.height < 4) {
            [_path removeAllObjects];      // 小さすぎる囲みはやり直し
            [self invalidateAll];
            return;
        }
        [self commitFree];
        return;
    }

    if (_sel.size.width < 4 || _sel.size.height < 4) {
        // 小さすぎる選択はやり直し
        _hasSel = NO;
        _sel = NSZeroRect;
        [self invalidateAll];
        return;
    }
    [self commit];   // 離した時点で確定し、編集ウィンドウへ渡す
}

- (void)viewCancel { [self cancel]; }

- (void)viewCommit
{
    if (_mode == FSOverlayModeRect && _hasSel) [self commit];
}

- (void)viewToggleMode:(FSOverlayMode)mode
{
    if (_dragging || mode == _mode) return;   // 描いている最中は受け付けない
    _mode   = mode;
    _hasSel = NO;
    _sel    = NSZeroRect;
    [_path removeAllObjects];
    [self invalidateAll];
}

// ---- 確定 -----------------------------------------------------

- (NSRect)pathBounds
{
    if (!_path.count) return NSZeroRect;
    NSPoint p0 = _path[0].pointValue;
    CGFloat l = p0.x, r = p0.x, b = p0.y, t = p0.y;
    for (NSValue *v in _path) {
        const NSPoint p = v.pointValue;
        l = MIN(l, p.x); r = MAX(r, p.x);
        b = MIN(b, p.y); t = MAX(t, p.y);
    }
    return NSIntersectionRect(FSRectLTRB(l, b, r, t), _capture.virtualFrame);
}

- (void)commit
{
    NSRect r = NSIntegralRect(NSIntersectionRect(_sel, _capture.virtualFrame));
    if (r.size.width < 1 || r.size.height < 1) { [self cancel]; return; }

    CGImageRef img = [_capture newCroppedImageForRect:r];
    [self hideNotifyingCancel:NO];   // 先にオーバーレイを畳んでから編集ウィンドウを出す

    if (img) {
        if (self.onSelected) self.onSelected(img, r.size);
        CGImageRelease(img);
    } else if (self.onCancelled) {
        self.onCancelled();
    }
}

- (void)commitFree
{
    NSBezierPath *shape = [NSBezierPath bezierPath];
    for (NSUInteger i = 0; i < _path.count; ++i) {
        const NSPoint p = _path[i].pointValue;
        if (i == 0) [shape moveToPoint:p]; else [shape lineToPoint:p];
    }
    [shape closePath];

    const NSRect bb = [self pathBounds];
    CGImageRef img = [_capture newCroppedImageForPath:shape];
    [self hideNotifyingCancel:NO];

    if (img) {
        if (self.onSelected) self.onSelected(img, bb.size);
        CGImageRelease(img);
    } else if (self.onCancelled) {
        self.onCancelled();
    }
}

@end
