#import "FSAppDelegate.h"
#import "FSConfig.h"
#import "FSCapture.h"
#import "FSOverlay.h"
#import "FSEditor.h"
#import "FSHotkey.h"
#import "FSUpdate.h"
#import "FSIcons.h"
#import "FSImageIO.h"

// 自動起動用の LaunchAgent。署名の有無に左右されず、消せば元に戻る。
static NSString *const kLaunchAgentLabel = @"com.fastshot.mac";

@implementation FSAppDelegate {
    FSConfig      *_cfg;
    FSCapture     *_capture;
    FSOverlay     *_overlay;
    NSStatusItem  *_statusItem;
    NSMutableArray<FSEditor *> *_editors;
    BOOL           _askedForPermission;
}

// ---------------------------------------------------------------- 起動

- (void)applicationDidFinishLaunching:(NSNotification *)n
{
    _editors = [NSMutableArray array];

    _cfg = [[FSConfig alloc] init];
    [_cfg load];
    [_cfg save];        // 旧版の ini に新しい項目を補って書き戻す

    _capture = [[FSCapture alloc] init];
    _overlay = [[FSOverlay alloc] initWithCapture:_capture];

    __weak typeof(self) weakSelf = self;
    _overlay.onSelected = ^(CGImageRef image, NSSize pointSize) {
        [weakSelf openEditorWithImage:image pointSize:pointSize];
    };

    [self buildMainMenu];
    [self buildStatusItem];

    // メニューバーだけの常駐アプリとして始める（Dock には出さない）
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];

    [self registerHotkeyAnnouncingFailure:YES];

    // 画面構成をあらかじめ読んでおくと、ホットキーを押してからが速い
    [_capture prewarm];
    [[NSNotificationCenter defaultCenter] addObserver:self
                                             selector:@selector(screensChanged:)
                                                 name:NSApplicationDidChangeScreenParametersNotification
                                               object:nil];

    if (_cfg.checkOnStartup) [self checkForUpdatesManual:NO];
}

- (void)screensChanged:(NSNotification *)n
{
    [_capture prewarm];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app
{
    return NO;   // 編集ウィンドウを全部閉じても常駐は続ける
}

// ---------------------------------------------------------------- メニューバーの項目

- (void)buildStatusItem
{
    _statusItem = [[NSStatusBar systemStatusBar] statusItemWithLength:NSSquareStatusItemLength];
    _statusItem.button.image = FSMakeStatusItemImage(18);
    _statusItem.button.target = self;
    _statusItem.button.action = @selector(statusItemClicked:);
    [_statusItem.button sendActionOn:NSEventMaskLeftMouseUp | NSEventMaskRightMouseUp];
    [self updateStatusItemTooltip];
}

- (void)updateStatusItemTooltip
{
    _statusItem.button.toolTip =
        [NSString stringWithFormat:@"FastShot — press %@ to capture", [_cfg hotkeyDisplayString]];
}

// 左クリックでキャプチャ、右クリック（と Control クリック）でメニュー。
// Windows 版のトレイアイコンと同じ操作感にしてある。
- (void)statusItemClicked:(id)sender
{
    NSEvent *e = [NSApp currentEvent];
    const BOOL rightish = (e.type == NSEventTypeRightMouseUp) ||
                          (e.modifierFlags & NSEventModifierFlagControl);
    if (rightish) [self showStatusMenu];
    else          [self startCapture:FSOverlayModeRect];
}

- (void)showStatusMenu
{
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"FastShot"];
    menu.autoenablesItems = NO;

    NSMenuItem *(^add)(NSString *, SEL, BOOL) = ^(NSString *title, SEL sel, BOOL checked) {
        NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:title action:sel keyEquivalent:@""];
        it.target = self;
        it.state = checked ? NSControlStateValueOn : NSControlStateValueOff;
        [menu addItem:it];
        return it;
    };
    void (^addDisabled)(NSString *) = ^(NSString *title) {
        NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
        it.enabled = NO;
        [menu addItem:it];
    };

    addDisabled([@"FastShot  " stringByAppendingString:FASTSHOT_VERSION]);
    [menu addItem:[NSMenuItem separatorItem]];

    add([NSString stringWithFormat:@"New capture (rectangle)    %@", [_cfg hotkeyDisplayString]],
        @selector(menuCapture:), NO);
    add(@"New capture (freehand)", @selector(menuCaptureFree:), NO);
    add(@"Change shortcut…",       @selector(menuChangeHotkey:), NO);
    [menu addItem:[NSMenuItem separatorItem]];

    addDisabled([@"Save to: " stringByAppendingString:[self shortenedSaveDir]]);
    add(@"    Open folder",     @selector(menuOpenDir:), NO);
    add(@"    Change folder…",  @selector(menuChooseDir:), NO);
    [menu addItem:[NSMenuItem separatorItem]];

    add(@"Auto-save PNG",                    @selector(menuToggleAutoSave:), _cfg.autoSave);
    add(@"Copy on every edit",               @selector(menuToggleLiveCopy:), _cfg.liveCopy);
    add(@"Copy to clipboard when finished",  @selector(menuToggleAutoCopy:), _cfg.autoCopy);
    add(@"Open at login",                    @selector(menuToggleAutoStart:), [self isAutoStart]);
    [menu addItem:[NSMenuItem separatorItem]];

    add(@"Open config file",   @selector(menuOpenConfig:), NO);
    add(@"Check for updates…", @selector(menuCheckUpdates:), NO);
    add(@"Quit FastShot",      @selector(menuQuit:), NO);

    [menu popUpMenuPositioningItem:nil
                        atLocation:NSMakePoint(0, _statusItem.button.bounds.size.height + 5)
                            inView:_statusItem.button];
}

- (NSString *)shortenedSaveDir
{
    NSString *dir = _cfg.saveDir;
    if (!dir.length) return @"(not set)";
    dir = [dir stringByAbbreviatingWithTildeInPath];
    if (dir.length <= 48) return dir;
    return [NSString stringWithFormat:@"…%@", [dir substringFromIndex:dir.length - 47]];
}

// ---------------------------------------------------------------- 標準のメニューバー
//
// 編集ウィンドウを開いている間だけ Dock とメニューバーに出る。
// これで ⌘Z や ⌘S、文字入力中の ⌘V が普通に使えるようになる。

- (void)buildMainMenu
{
    NSMenu *main = [[NSMenu alloc] init];

    // アプリメニュー
    NSMenuItem *appItem = [[NSMenuItem alloc] init];
    NSMenu *app = [[NSMenu alloc] init];
    [app addItemWithTitle:@"New Capture" action:@selector(menuCapture:) keyEquivalent:@""].target = self;
    [app addItem:[NSMenuItem separatorItem]];
    [app addItemWithTitle:@"Hide FastShot" action:@selector(hide:) keyEquivalent:@"h"];
    [app addItem:[NSMenuItem separatorItem]];
    [app addItemWithTitle:@"Quit FastShot" action:@selector(menuQuit:) keyEquivalent:@"q"].target = self;
    appItem.submenu = app;
    [main addItem:appItem];

    // ファイル
    NSMenuItem *fileItem = [[NSMenuItem alloc] init];
    NSMenu *file = [[NSMenu alloc] initWithTitle:@"File"];
    [file addItemWithTitle:@"New Capture" action:@selector(fsNewCapture:) keyEquivalent:@"n"];
    [file addItem:[NSMenuItem separatorItem]];
    [file addItemWithTitle:@"Save"      action:@selector(fsSave:)   keyEquivalent:@"s"];
    NSMenuItem *saveAs = [file addItemWithTitle:@"Save As…" action:@selector(fsSaveAs:) keyEquivalent:@"s"];
    saveAs.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [file addItem:[NSMenuItem separatorItem]];
    [file addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
    fileItem.submenu = file;
    [main addItem:fileItem];

    // 編集
    NSMenuItem *editItem = [[NSMenuItem alloc] init];
    NSMenu *edit = [[NSMenu alloc] initWithTitle:@"Edit"];
    [edit addItemWithTitle:@"Undo" action:@selector(fsUndo:) keyEquivalent:@"z"];
    NSMenuItem *redo = [edit addItemWithTitle:@"Redo" action:@selector(fsRedo:) keyEquivalent:@"z"];
    redo.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [edit addItem:[NSMenuItem separatorItem]];
    [edit addItemWithTitle:@"Cut"        action:@selector(cut:)       keyEquivalent:@"x"];
    [edit addItemWithTitle:@"Copy"       action:@selector(copy:)      keyEquivalent:@"c"];
    [edit addItemWithTitle:@"Paste"      action:@selector(paste:)     keyEquivalent:@"v"];
    [edit addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
    editItem.submenu = edit;
    [main addItem:editItem];

    // 表示
    NSMenuItem *viewItem = [[NSMenuItem alloc] init];
    NSMenu *view = [[NSMenu alloc] initWithTitle:@"View"];
    [view addItemWithTitle:@"Zoom In"     action:@selector(fsZoomIn:)     keyEquivalent:@"+"];
    [view addItemWithTitle:@"Zoom Out"    action:@selector(fsZoomOut:)    keyEquivalent:@"-"];
    [view addItemWithTitle:@"Actual Size" action:@selector(fsActualSize:) keyEquivalent:@"1"];
    [view addItemWithTitle:@"Fit to Window" action:@selector(fsFit:)      keyEquivalent:@"0"];
    viewItem.submenu = view;
    [main addItem:viewItem];

    // ウインドウ
    NSMenuItem *winItem = [[NSMenuItem alloc] init];
    NSMenu *win = [[NSMenu alloc] initWithTitle:@"Window"];
    [win addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [win addItemWithTitle:@"Bring All to Front" action:@selector(arrangeInFront:) keyEquivalent:@""];
    winItem.submenu = win;
    [main addItem:winItem];

    NSApp.mainMenu = main;
    NSApp.windowsMenu = win;
}

// 編集ウィンドウの有無に応じて Dock アイコンとメニューバーを出し入れする
- (void)updateActivationPolicy
{
    const BOOL wantRegular = _editors.count > 0;
    const NSApplicationActivationPolicy want = wantRegular
        ? NSApplicationActivationPolicyRegular : NSApplicationActivationPolicyAccessory;
    if (NSApp.activationPolicy == want) return;
    [NSApp setActivationPolicy:want];
    if (wantRegular) [NSApp activateIgnoringOtherApps:YES];
}

// ---------------------------------------------------------------- ホットキー

- (BOOL)registerHotkeyAnnouncingFailure:(BOOL)announce
{
    __weak typeof(self) weakSelf = self;
    const BOOL ok = [FSHotkey registerMods:_cfg.hotkeyMods vk:_cfg.hotkeyVk handler:^{
        [weakSelf startCapture:FSOverlayModeRect];
    }];

    if (!ok && announce) {
        NSAlert *a = [[NSAlert alloc] init];
        a.messageText = [NSString stringWithFormat:@"Could not register the shortcut %@.",
                         [_cfg hotkeyDisplayString]];
        a.informativeText = @"Another application may already be using it.\n\n"
                            @"Pick a different key from “Change shortcut…” in the menu bar.\n"
                            @"Capturing from the menu bar icon still works.";
        a.alertStyle = NSAlertStyleWarning;
        [a runModal];
    }
    return ok;
}

- (void)menuChangeHotkey:(id)sender
{
    NSUInteger mods = _cfg.hotkeyMods, vk = _cfg.hotkeyVk;
    const NSUInteger oldMods = mods, oldVk = vk;

    [NSApp activateIgnoringOtherApps:YES];
    if (![FSHotkey runRecorderWithMods:&mods vk:&vk]) return;

    _cfg.hotkeyMods = mods;
    _cfg.hotkeyVk   = vk;

    if ([self registerHotkeyAnnouncingFailure:NO]) {
        [_cfg save];
        [self updateStatusItemTooltip];
        return;
    }

    // 取れなかったので元に戻す
    _cfg.hotkeyMods = oldMods;
    _cfg.hotkeyVk   = oldVk;
    [self registerHotkeyAnnouncingFailure:NO];

    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = [NSString stringWithFormat:@"%@ could not be registered.",
                     [FSConfig displayStringForMods:mods vk:vk]];
    a.informativeText = [NSString stringWithFormat:
        @"Another application is using it. Reverted to %@.", [_cfg hotkeyDisplayString]];
    [a runModal];
}

// ---------------------------------------------------------------- キャプチャの流れ

- (void)startCapture:(FSOverlayMode)mode
{
    if (_overlay.visible) return;   // 既に選択中なら何もしない

    if (![FSCapture hasPermission]) {
        // 初回はここでシステムの確認ダイアログが出る。その上に自前の案内を
        // 重ねると読みづらいので、1 回目は黙って引き下がる。
        const BOOL first = !_askedForPermission;
        _askedForPermission = YES;
        [FSCapture requestPermission];
        if (![FSCapture hasPermission]) {
            if (!first) [self showPermissionAlert];
            return;
        }
    }
    [_overlay beginWithMode:mode];
}

- (void)showPermissionAlert
{
    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = @"FastShot needs permission to record the screen.";
    a.informativeText = @"Open System Settings ▸ Privacy & Security ▸ Screen Recording "
                        @"and turn on FastShot, then try again.\n\n"
                        @"（macOS では画面の取り込みに許可が要ります）";
    [a addButtonWithTitle:@"Open System Settings"];
    [a addButtonWithTitle:@"Later"];
    [NSApp activateIgnoringOtherApps:YES];
    if ([a runModal] == NSAlertFirstButtonReturn) {
        [[NSWorkspace sharedWorkspace] openURL:[NSURL URLWithString:
            @"x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture"]];
    }
}

- (void)openEditorWithImage:(CGImageRef)image pointSize:(NSSize)pointSize
{
    FSEditor *ed = [[FSEditor alloc] initWithConfig:_cfg];

    __weak typeof(self) weakSelf = self;
    ed.onNewCapture = ^(FSEditor *editor) {
        // 自分のウィンドウは撮影対象から外してあるので、隠さずそのまま撮れる
        [weakSelf startCapture:FSOverlayModeRect];
    };
    ed.onClosed = ^(FSEditor *editor) {
        [weakSelf editorClosed:editor];
    };

    [_editors addObject:ed];
    [self updateActivationPolicy];
    [ed openImage:image pointSize:pointSize];
}

- (void)editorClosed:(FSEditor *)editor
{
    [_editors removeObject:editor];
    // 後片付けは呼び出し元（ウィンドウを閉じる処理）から戻ってから行う
    dispatch_async(dispatch_get_main_queue(), ^{ [self updateActivationPolicy]; });
}

// ---------------------------------------------------------------- メニューの動作

- (void)menuCapture:(id)sender     { [self startCapture:FSOverlayModeRect]; }
- (void)menuCaptureFree:(id)sender { [self startCapture:FSOverlayModeFree]; }

- (void)menuOpenDir:(id)sender
{
    if (_cfg.saveDir.length && FSEnsureDirectory(_cfg.saveDir)) {
        [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:_cfg.saveDir]];
        return;
    }
    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = @"The save folder is not set, or it could not be created.";
    a.informativeText = @"Please pick one from “Change folder…”.";
    [a runModal];
}

- (void)menuChooseDir:(id)sender
{
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = NO;
    panel.canChooseDirectories = YES;
    panel.canCreateDirectories = YES;
    panel.allowsMultipleSelection = NO;
    panel.title = @"Choose the folder for screenshots";
    panel.prompt = @"Save here";
    if (_cfg.saveDir.length && FSEnsureDirectory(_cfg.saveDir))
        panel.directoryURL = [NSURL fileURLWithPath:_cfg.saveDir];

    [NSApp activateIgnoringOtherApps:YES];
    if ([panel runModal] != NSModalResponseOK) return;

    NSString *dir = panel.URL.path;
    if (!dir.length) return;

    // 選んだ場所に本当に書けるか確かめてから採用する
    if (!FSEnsureDirectory(dir) || !FSIsWritableDirectory(dir)) {
        NSAlert *a = [[NSAlert alloc] init];
        a.messageText = @"Cannot save to this folder.";
        a.informativeText = [dir stringByAppendingString:
            @"\n\nPlease choose a folder you have write access to."];
        [a runModal];
        return;
    }
    _cfg.saveDir = dir;
    [_cfg save];
}

- (void)menuToggleAutoSave:(id)sender  { _cfg.autoSave = !_cfg.autoSave; [_cfg save]; }
- (void)menuToggleAutoCopy:(id)sender  { _cfg.autoCopy = !_cfg.autoCopy; [_cfg save]; }
- (void)menuToggleLiveCopy:(id)sender  { _cfg.liveCopy = !_cfg.liveCopy; [_cfg save]; }
- (void)menuToggleAutoStart:(id)sender { [self setAutoStart:![self isAutoStart]]; }

- (void)menuOpenConfig:(id)sender
{
    NSString *path = [FSConfig configPath];
    if (![[NSFileManager defaultManager] fileExistsAtPath:path]) [_cfg save];
    [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:path]];
}

- (void)menuCheckUpdates:(id)sender { [self checkForUpdatesManual:YES]; }

- (void)menuQuit:(id)sender { [NSApp terminate:nil]; }

// ---------------------------------------------------------------- 自動起動

- (NSString *)launchAgentPath
{
    NSString *dir = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/LaunchAgents"];
    return [dir stringByAppendingPathComponent:
            [kLaunchAgentLabel stringByAppendingPathExtension:@"plist"]];
}

- (BOOL)isAutoStart
{
    return [[NSFileManager defaultManager] fileExistsAtPath:[self launchAgentPath]];
}

- (void)setAutoStart:(BOOL)on
{
    NSString *path = [self launchAgentPath];
    NSFileManager *fm = [NSFileManager defaultManager];

    if (!on) {
        [fm removeItemAtPath:path error:nil];
        return;
    }

    NSString *exe = [[NSBundle mainBundle] executablePath];
    if (!exe.length) return;

    [fm createDirectoryAtPath:path.stringByDeletingLastPathComponent
  withIntermediateDirectories:YES attributes:nil error:nil];

    NSDictionary *plist = @{
        @"Label": kLaunchAgentLabel,
        @"ProgramArguments": @[ exe ],
        @"RunAtLoad": @YES,
    };
    if (![plist writeToFile:path atomically:YES]) return;

    // 次回のログインから有効になる。今すぐ効かせたい場合の読み込みも試みる。
    NSTask *task = [[NSTask alloc] init];
    task.launchPath = @"/bin/launchctl";
    task.arguments = @[ @"load", @"-w", path ];
    task.standardError = [NSFileHandle fileHandleWithNullDevice];
    task.standardOutput = [NSFileHandle fileHandleWithNullDevice];
    @try { [task launch]; } @catch (NSException *e) { /* 読み込めなくても次回ログインで効く */ }
}

// ---------------------------------------------------------------- 更新

- (void)checkForUpdatesManual:(BOOL)manual
{
    if (!_cfg.updateUrl.length) {
        if (manual) {
            NSAlert *a = [[NSAlert alloc] init];
            a.messageText = @"No update source is configured.";
            a.informativeText = @"Set [update] url in config.ini to an https:// address, "
                                @"then use “Check for updates…” again.";
            [NSApp activateIgnoringOtherApps:YES];
            [a runModal];
        }
        return;
    }

    [FSUpdate checkURL:_cfg.updateUrl completion:^(FSUpdateInfo *info, NSString *error) {
        if (!info.newer) {
            if (!manual) return;
            NSAlert *a = [[NSAlert alloc] init];
            a.messageText = error.length
                ? @"Could not check for updates."
                : [NSString stringWithFormat:@"FastShot %@ is up to date.", FASTSHOT_VERSION];
            if (error.length) a.informativeText = error;
            [NSApp activateIgnoringOtherApps:YES];
            [a runModal];
            return;
        }

        NSAlert *a = [[NSAlert alloc] init];
        a.messageText = [NSString stringWithFormat:@"FastShot %@ is available.", info.version];
        NSMutableString *text = [NSMutableString stringWithFormat:
            @"You are running %@.\n\n", FASTSHOT_VERSION];
        if (info.notes.length) [text appendFormat:@"%@\n\n", info.notes];
        [text appendString:@"Open the download page?"];
        a.informativeText = text;
        [a addButtonWithTitle:@"Open download page"];
        [a addButtonWithTitle:@"Later"];
        [NSApp activateIgnoringOtherApps:YES];

        if ([a runModal] == NSAlertFirstButtonReturn && info.url.length) {
            NSURL *url = [NSURL URLWithString:info.url];
            if (url) [[NSWorkspace sharedWorkspace] openURL:url];
        }
    }];
}

@end
