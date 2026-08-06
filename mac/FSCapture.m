#import "FSCapture.h"
#import <ScreenCaptureKit/ScreenCaptureKit.h>

@implementation FSDisplayShot

- (void)dealloc
{
    if (_image) CGImageRelease(_image);
}

- (void)setImage:(CGImageRef)image
{
    if (_image == image) return;
    if (_image) CGImageRelease(_image);
    _image = image ? CGImageRetain(image) : NULL;
}

@end

// ---------------------------------------------------------------- FSCapture

@implementation FSCapture {
    SCShareableContent *_content;
    NSArray<FSDisplayShot *> *_shots;
}

+ (BOOL)hasPermission
{
    return CGPreflightScreenCaptureAccess();
}

+ (BOOL)requestPermission
{
    // 未許可なら、ここでシステムのダイアログが出る（初回のみ）
    return CGRequestScreenCaptureAccess();
}

- (NSArray<FSDisplayShot *> *)shots { return _shots ?: @[]; }

- (NSRect)virtualFrame
{
    NSRect r = NSZeroRect;
    BOOL first = YES;
    for (NSScreen *s in [NSScreen screens]) {
        r = first ? s.frame : NSUnionRect(r, s.frame);
        first = NO;
    }
    return r;
}

// displayID から AppKit の NSScreen を引く（座標系と倍率をここから取る）
static NSScreen *ScreenForDisplayID(CGDirectDisplayID did)
{
    for (NSScreen *s in [NSScreen screens]) {
        NSNumber *n = s.deviceDescription[@"NSScreenNumber"];
        if (n && (CGDirectDisplayID)n.unsignedIntValue == did) return s;
    }
    return nil;
}

- (void)prewarm
{
    // まだ許可されていないときに呼ぶと、その場でシステムの確認ダイアログが出る。
    // ログイン時に自動起動している場合、毎回それが出るのは鬱陶しいので、
    // 許可の確認は実際に撮ろうとしたときまで先送りする。
    if (!CGPreflightScreenCaptureAccess()) return;

    // 起動時に済ませておけば、ホットキーを押したときは撮るだけで済む
    [SCShareableContent getShareableContentWithCompletionHandler:^(SCShareableContent *c, NSError *e) {
        if (c) self->_content = c;
    }];
}

// 画面構成の取得。手元に無ければ同期的に取り直す。
- (SCShareableContent *)contentWaitingUpTo:(NSTimeInterval)timeout
{
    if (_content.displays.count) return _content;

    __block SCShareableContent *result = nil;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    [SCShareableContent getShareableContentWithCompletionHandler:^(SCShareableContent *c, NSError *e) {
        result = c;
        dispatch_semaphore_signal(sem);
    }];
    dispatch_semaphore_wait(sem, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(timeout * NSEC_PER_SEC)));
    if (result) _content = result;
    return _content;
}

// 自分自身のアプリ（＝編集ウィンドウやメニュー）を除外した絞り込みを作る。
// Windows 版のように「撮る前に自分のウィンドウを隠して待つ」必要がなくなる。
- (SCContentFilter *)filterForDisplay:(SCDisplay *)display content:(SCShareableContent *)content
{
    NSMutableArray<SCRunningApplication *> *mine = [NSMutableArray array];
    const pid_t self_pid = [NSProcessInfo processInfo].processIdentifier;
    for (SCRunningApplication *app in content.applications) {
        if (app.processID == self_pid) [mine addObject:app];
    }
    return [[SCContentFilter alloc] initWithDisplay:display
                             excludingApplications:mine
                                  exceptingWindows:@[]];
}

- (BOOL)captureAllDisplays
{
    SCShareableContent *content = [self contentWaitingUpTo:3.0];
    if (!content.displays.count) return NO;

    NSMutableArray<FSDisplayShot *> *shots = [NSMutableArray array];
    dispatch_group_t group = dispatch_group_create();
    NSLock *lock = [[NSLock alloc] init];

    for (SCDisplay *d in content.displays) {
        NSScreen *screen = ScreenForDisplayID(d.displayID);
        if (!screen) continue;   // AppKit から見えないモニタは扱えない

        const CGFloat scale = screen.backingScaleFactor;
        const NSRect  frame = screen.frame;

        SCContentFilter *filter = [self filterForDisplay:d content:content];
        SCStreamConfiguration *cfg = [[SCStreamConfiguration alloc] init];
        cfg.width  = (size_t)llround(frame.size.width  * scale);
        cfg.height = (size_t)llround(frame.size.height * scale);
        cfg.captureResolution = SCCaptureResolutionBest;
        cfg.showsCursor = NO;

        dispatch_group_enter(group);
        [SCScreenshotManager captureImageWithFilter:filter
                                      configuration:cfg
                                  completionHandler:^(CGImageRef img, NSError *err) {
            if (img) {
                FSDisplayShot *shot = [[FSDisplayShot alloc] init];
                shot.displayID = d.displayID;
                shot.frame     = frame;
                shot.scale     = scale;
                shot.image     = img;
                [lock lock];
                [shots addObject:shot];
                [lock unlock];
            }
            dispatch_group_leave(group);
        }];
    }

    // モニタごとの撮影は並行して走る。全部揃うまで待つ。
    dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, (int64_t)(4.0 * NSEC_PER_SEC)));

    [lock lock];
    _shots = [shots copy];
    [lock unlock];

    // 次回に備えて画面構成を取り直しておく（モニタの抜き差しに追従する）
    [self prewarm];

    return _shots.count > 0;
}

// 切り出しに使う倍率。またがっているモニタの中でいちばん精細なものに合わせる。
- (CGFloat)outputScaleForRect:(NSRect)rect
{
    CGFloat scale = 1.0;
    for (FSDisplayShot *s in self.shots) {
        if (NSIsEmptyRect(NSIntersectionRect(s.frame, rect))) continue;
        scale = MAX(scale, s.scale);
    }
    return scale;
}

// 撮った各モニタの絵を、rect を左上原点とする 1 枚のビットマップに並べ直す
- (CGContextRef)newComposedContextForRect:(NSRect)rect scale:(CGFloat)scale CF_RETURNS_RETAINED
{
    const size_t w = (size_t)llround(rect.size.width  * scale);
    const size_t h = (size_t)llround(rect.size.height * scale);
    if (w == 0 || h == 0) return NULL;

    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx = CGBitmapContextCreate(NULL, w, h, 8, 0, cs,
                                             kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
    CGColorSpaceRelease(cs);
    if (!ctx) return NULL;

    // 画像の外側にあたる部分（モニタの無い領域）は白で埋める
    CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
    CGContextFillRect(ctx, CGRectMake(0, 0, w, h));

    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);

    // CGBitmapContext は左下原点。AppKit の座標もそうなので、そのまま置ける。
    for (FSDisplayShot *s in self.shots) {
        if (!s.image) continue;
        if (NSIsEmptyRect(NSIntersectionRect(s.frame, rect))) continue;

        const CGRect dest = CGRectMake((s.frame.origin.x - rect.origin.x) * scale,
                                       (s.frame.origin.y - rect.origin.y) * scale,
                                       s.frame.size.width  * scale,
                                       s.frame.size.height * scale);
        CGContextDrawImage(ctx, dest, s.image);
    }
    return ctx;
}

- (CGImageRef)newCroppedImageForRect:(NSRect)globalRect
{
    if (globalRect.size.width < 1 || globalRect.size.height < 1) return NULL;

    const CGFloat scale = [self outputScaleForRect:globalRect];
    CGContextRef ctx = [self newComposedContextForRect:globalRect scale:scale];
    if (!ctx) return NULL;

    CGImageRef out = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    return out;
}

- (CGImageRef)newCroppedImageForPath:(NSBezierPath *)globalPath
{
    if (!globalPath || globalPath.elementCount < 3) return NULL;

    const NSRect bounds = NSIntersectionRect(globalPath.bounds, self.virtualFrame);
    if (bounds.size.width < 4 || bounds.size.height < 4) return NULL;

    const CGFloat scale = [self outputScaleForRect:bounds];
    CGContextRef ctx = [self newComposedContextForRect:bounds scale:scale];
    if (!ctx) return NULL;

    // 囲みの外を白で塗り潰す。
    // 「白い紙に切り抜きを貼った」見た目にしたいので、内側だけ残す。
    const size_t w = CGBitmapContextGetWidth(ctx);
    const size_t h = CGBitmapContextGetHeight(ctx);

    CGContextSaveGState(ctx);
    CGContextBeginPath(ctx);
    CGContextAddRect(ctx, CGRectMake(0, 0, w, h));

    // 囲みの経路を、切り出し範囲を基準にした画素座標へ移す
    CGAffineTransform t = CGAffineTransformMakeScale(scale, scale);
    t = CGAffineTransformTranslate(t, -bounds.origin.x, -bounds.origin.y);
    CGPathRef shape = CGPathCreateCopyByTransformingPath(globalPath.CGPath, &t);
    CGContextAddPath(ctx, shape);
    CGPathRelease(shape);

    // 外側 = 全体から囲みを引いた部分（even-odd で塗る）
    CGContextSetRGBFillColor(ctx, 1, 1, 1, 1);
    CGContextEOFillPath(ctx);
    CGContextRestoreGState(ctx);

    CGImageRef out = CGBitmapContextCreateImage(ctx);
    CGContextRelease(ctx);
    return out;
}

@end
