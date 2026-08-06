// FastShot for macOS - 共通の定義
//
// Windows 版 (src/) の移植。座標の考え方は元と揃えてある。
//   画像座標 : 左上原点・y 下向き・1 単位 = 画像 1px
//   表示座標 : 反転ビュー (isFlipped=YES) 上の座標。y は下向き。
// このおかげで元の計算式をほぼそのまま使える。
#import <Cocoa/Cocoa.h>

#define FASTSHOT_VERSION @"1.2.0"

// ホットキーの修飾キー。Windows 版の config.ini と同じ数値にしてある。
// （Win キーの位置には Command を割り当てる）
typedef NS_OPTIONS(NSUInteger, FSMod) {
    FSModOption  = 1,   // Windows の MOD_ALT
    FSModControl = 2,
    FSModShift   = 4,
    FSModCommand = 8,   // Windows の MOD_WIN
};

// 画面を覆う減光の強さ (0.0-1.0)。Windows 版の kDimAlpha=130 に相当。
static const CGFloat kFSDimAlpha = 130.0 / 255.0;

// 選択枠の色
#define FSAccentColor  [NSColor colorWithSRGBRed:0.0 green:150/255.0 blue:1.0 alpha:1.0]
#define FSBarBackColor [NSColor colorWithSRGBRed:30/255.0 green:30/255.0 blue:34/255.0 alpha:0.92]
#define FSBarTextColor [NSColor colorWithSRGBRed:235/255.0 green:235/255.0 blue:240/255.0 alpha:1.0]

// 8bit の RGB から NSColor を作る（元コードの RGB() マクロの代わり）
static inline NSColor *FSRGB(int r, int g, int b)
{
    return [NSColor colorWithSRGBRed:r / 255.0 green:g / 255.0 blue:b / 255.0 alpha:1.0];
}

// 設定ファイルに整数で持つための色。COLORREF の代わり。
typedef struct {
    int r, g, b;
} FSColor;

static inline FSColor FSColorMake(int r, int g, int b) { FSColor c = {r, g, b}; return c; }
static inline BOOL FSColorEqual(FSColor a, FSColor b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
static inline NSColor *FSColorToNS(FSColor c) { return FSRGB(c.r, c.g, c.b); }

// 背景の明るさに応じて、番号を白と黒のどちらで書くか決める
static inline FSColor FSBadgeTextColor(FSColor bg)
{
    const int lum = (bg.r * 299 + bg.g * 587 + bg.b * 114) / 1000;
    return (lum > 140) ? FSColorMake(20, 20, 20) : FSColorMake(255, 255, 255);
}

// 左上/右下で矩形を作る（元コードの RECT に相当する使い方をする）
static inline NSRect FSRectLTRB(CGFloat l, CGFloat t, CGFloat r, CGFloat b)
{
    return NSMakeRect(l, t, r - l, b - t);
}
static inline CGFloat FSMinX(NSRect r) { return r.origin.x; }
static inline CGFloat FSMinY(NSRect r) { return r.origin.y; }
static inline CGFloat FSMaxX(NSRect r) { return r.origin.x + r.size.width; }
static inline CGFloat FSMaxY(NSRect r) { return r.origin.y + r.size.height; }

// 空でも潰れない和（NSUnionRect は空矩形を無視するので自前で持つ）
static inline NSRect FSUnion(NSRect a, NSRect b)
{
    return FSRectLTRB(MIN(FSMinX(a), FSMinX(b)), MIN(FSMinY(a), FSMinY(b)),
                      MAX(FSMaxX(a), FSMaxX(b)), MAX(FSMaxY(a), FSMaxY(b)));
}
static inline NSRect FSInflate(NSRect r, CGFloat dx, CGFloat dy)
{
    return NSMakeRect(r.origin.x - dx, r.origin.y - dy,
                      r.size.width + dx * 2, r.size.height + dy * 2);
}
static inline CGFloat FSClampF(CGFloat v, CGFloat lo, CGFloat hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}
static inline int FSClampI(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}
