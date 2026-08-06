#import "FSHotkey.h"
#import "FSConfig.h"
#import <Carbon/Carbon.h>

// Windows の仮想キーコード <-> macOS のキーコード
typedef struct { NSUInteger vk; UInt32 mac; } FSKeyPair;

static const FSKeyPair kKeyMap[] = {
    {'A', kVK_ANSI_A}, {'B', kVK_ANSI_B}, {'C', kVK_ANSI_C}, {'D', kVK_ANSI_D},
    {'E', kVK_ANSI_E}, {'F', kVK_ANSI_F}, {'G', kVK_ANSI_G}, {'H', kVK_ANSI_H},
    {'I', kVK_ANSI_I}, {'J', kVK_ANSI_J}, {'K', kVK_ANSI_K}, {'L', kVK_ANSI_L},
    {'M', kVK_ANSI_M}, {'N', kVK_ANSI_N}, {'O', kVK_ANSI_O}, {'P', kVK_ANSI_P},
    {'Q', kVK_ANSI_Q}, {'R', kVK_ANSI_R}, {'S', kVK_ANSI_S}, {'T', kVK_ANSI_T},
    {'U', kVK_ANSI_U}, {'V', kVK_ANSI_V}, {'W', kVK_ANSI_W}, {'X', kVK_ANSI_X},
    {'Y', kVK_ANSI_Y}, {'Z', kVK_ANSI_Z},

    {'0', kVK_ANSI_0}, {'1', kVK_ANSI_1}, {'2', kVK_ANSI_2}, {'3', kVK_ANSI_3},
    {'4', kVK_ANSI_4}, {'5', kVK_ANSI_5}, {'6', kVK_ANSI_6}, {'7', kVK_ANSI_7},
    {'8', kVK_ANSI_8}, {'9', kVK_ANSI_9},

    {0x70, kVK_F1},  {0x71, kVK_F2},  {0x72, kVK_F3},  {0x73, kVK_F4},
    {0x74, kVK_F5},  {0x75, kVK_F6},  {0x76, kVK_F7},  {0x77, kVK_F8},
    {0x78, kVK_F9},  {0x79, kVK_F10}, {0x7A, kVK_F11}, {0x7B, kVK_F12},

    {0x20, kVK_Space},        {0x0D, kVK_Return},      {0x09, kVK_Tab},
    {0x08, kVK_Delete},       {0x2E, kVK_ForwardDelete},
    {0x24, kVK_Home},         {0x23, kVK_End},
    {0x21, kVK_PageUp},       {0x22, kVK_PageDown},
    {0x25, kVK_LeftArrow},    {0x27, kVK_RightArrow},
    {0x26, kVK_UpArrow},      {0x28, kVK_DownArrow},

    {0xBC, kVK_ANSI_Comma},   {0xBE, kVK_ANSI_Period}, {0xBF, kVK_ANSI_Slash},
    {0xBA, kVK_ANSI_Semicolon}, {0xDE, kVK_ANSI_Quote},
    {0xDB, kVK_ANSI_LeftBracket}, {0xDD, kVK_ANSI_RightBracket},
    {0xDC, kVK_ANSI_Backslash}, {0xC0, kVK_ANSI_Grave},
    {0xBD, kVK_ANSI_Minus},   {0xBB, kVK_ANSI_Equal},
};
static const int kKeyMapCount = (int)(sizeof(kKeyMap) / sizeof(kKeyMap[0]));

static EventHotKeyRef  gHotKeyRef  = NULL;
static EventHandlerRef gHandlerRef = NULL;
static void (^gHandler)(void)      = nil;

static OSStatus HotKeyCallback(EventHandlerCallRef next, EventRef event, void *userData)
{
    if (gHandler) gHandler();
    return noErr;
}

// 押したキーをそのまま拾うビュー（設定の小窓で使う）
@interface FSHotkeyCaptureView : NSView
@property (nonatomic) NSUInteger mods;
@property (nonatomic) NSUInteger vk;
@end

@implementation FSHotkey

+ (UInt32)macKeyCodeForVk:(NSUInteger)vk
{
    for (int i = 0; i < kKeyMapCount; ++i)
        if (kKeyMap[i].vk == vk) return kKeyMap[i].mac;
    return UINT32_MAX;
}

+ (NSUInteger)vkForMacKeyCode:(UInt32)code
{
    for (int i = 0; i < kKeyMapCount; ++i)
        if (kKeyMap[i].mac == code) return kKeyMap[i].vk;
    return 0;
}

static UInt32 CarbonMods(NSUInteger mods)
{
    UInt32 m = 0;
    if (mods & FSModControl) m |= controlKey;
    if (mods & FSModOption)  m |= optionKey;
    if (mods & FSModShift)   m |= shiftKey;
    if (mods & FSModCommand) m |= cmdKey;
    return m;
}

+ (BOOL)registerMods:(NSUInteger)mods vk:(NSUInteger)vk handler:(void (^)(void))handler
{
    [self unregister];

    const UInt32 code = [self macKeyCodeForVk:vk];
    if (code == UINT32_MAX) return NO;

    gHandler = [handler copy];

    if (!gHandlerRef) {
        EventTypeSpec type = { kEventClassKeyboard, kEventHotKeyPressed };
        InstallEventHandler(GetApplicationEventTarget(), &HotKeyCallback, 1, &type, NULL, &gHandlerRef);
    }

    EventHotKeyID hkid = { 'FSht', 1 };
    const OSStatus err = RegisterEventHotKey(code, CarbonMods(mods), hkid,
                                             GetApplicationEventTarget(), 0, &gHotKeyRef);
    if (err != noErr) {
        gHotKeyRef = NULL;
        return NO;
    }
    return YES;
}

+ (void)unregister
{
    if (gHotKeyRef) {
        UnregisterEventHotKey(gHotKeyRef);
        gHotKeyRef = NULL;
    }
}

// ---------------------------------------------------------------- 設定の小窓

+ (BOOL)runRecorderWithMods:(NSUInteger *)mods vk:(NSUInteger *)vk
{
    NSWindow *panel = [[NSWindow alloc]
        initWithContentRect:NSMakeRect(0, 0, 380, 168)
                  styleMask:NSWindowStyleMaskTitled
                    backing:NSBackingStoreBuffered
                      defer:NO];
    panel.title = @"Change shortcut";

    NSView *content = panel.contentView;

    NSTextField *label = [NSTextField labelWithString:
        @"Press the new shortcut key.\nIt must include ⌃ Control, ⌥ Option or ⌘ Command."];
    label.frame = NSMakeRect(20, 112, 340, 40);
    label.alignment = NSTextAlignmentCenter;
    label.font = [NSFont systemFontOfSize:12];
    [content addSubview:label];

    FSHotkeyCaptureView *capture = [[FSHotkeyCaptureView alloc]
        initWithFrame:NSMakeRect(20, 62, 340, 44)];
    capture.mods = *mods;
    capture.vk   = *vk;
    [content addSubview:capture];

    NSButton *ok = [NSButton buttonWithTitle:@"OK" target:NSApp action:@selector(stopModal)];
    ok.frame = NSMakeRect(268, 16, 92, 30);
    [content addSubview:ok];

    NSButton *cancel = [NSButton buttonWithTitle:@"Cancel" target:NSApp action:@selector(abortModal)];
    cancel.frame = NSMakeRect(168, 16, 92, 30);
    [content addSubview:cancel];

    [panel center];
    [panel makeKeyAndOrderFront:nil];
    [panel makeFirstResponder:capture];
    [NSApp activateIgnoringOtherApps:YES];

    const NSModalResponse r = [NSApp runModalForWindow:panel];
    [panel orderOut:nil];

    if (r != NSModalResponseStop || !capture.vk) return NO;

    // 修飾キー無し / Shift だけ は禁止（普通の入力を奪ってしまうため）
    if (!(capture.mods & (FSModControl | FSModOption | FSModCommand))) {
        NSAlert *a = [[NSAlert alloc] init];
        a.messageText = @"Please combine the key with ⌃ Control, ⌥ Option or ⌘ Command.";
        [a runModal];
        return NO;
    }

    *mods = capture.mods;
    *vk   = capture.vk;
    return YES;
}

@end

@implementation FSHotkeyCaptureView

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }

- (void)drawRect:(NSRect)dirty
{
    [[NSColor textBackgroundColor] setFill];
    NSRectFill(self.bounds);
    [[NSColor separatorColor] setStroke];
    [NSBezierPath strokeRect:NSInsetRect(self.bounds, 0.5, 0.5)];

    NSString *text = _vk ? [FSConfig displayStringForMods:_mods vk:_vk]
                         : @"Press the new shortcut…";
    NSDictionary *attrs = @{
        NSFontAttributeName: [NSFont systemFontOfSize:_vk ? 20 : 13],
        NSForegroundColorAttributeName: _vk ? [NSColor labelColor] : [NSColor secondaryLabelColor] };
    const NSSize sz = [text sizeWithAttributes:attrs];
    [text drawAtPoint:NSMakePoint(NSMidX(self.bounds) - sz.width / 2,
                                  NSMidY(self.bounds) - sz.height / 2)
       withAttributes:attrs];
}

- (void)keyDown:(NSEvent *)e
{
    NSUInteger mods = 0;
    const NSEventModifierFlags f = e.modifierFlags;
    if (f & NSEventModifierFlagControl) mods |= FSModControl;
    if (f & NSEventModifierFlagOption)  mods |= FSModOption;
    if (f & NSEventModifierFlagShift)   mods |= FSModShift;
    if (f & NSEventModifierFlagCommand) mods |= FSModCommand;

    const NSUInteger vk = [FSHotkey vkForMacKeyCode:(UInt32)e.keyCode];
    if (!vk) { NSBeep(); return; }

    _mods = mods;
    _vk   = vk;
    self.needsDisplay = YES;
}

// 修飾キーだけでは決まらない。押している最中の表示だけ更新する。
- (void)flagsChanged:(NSEvent *)e { self.needsDisplay = YES; }

@end
