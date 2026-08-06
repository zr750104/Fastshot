// FastShot for macOS — 起動が速いスクリーンショットツール
//
// メニューバーに常駐し、グローバルホットキーで即座に範囲選択を出す。
// 範囲を決めると選択画面は閉じ、普通のウィンドウとして編集画面が開くので、
// 編集中でも他のアプリをそのまま操作できる。
#import <Cocoa/Cocoa.h>
#import "FSAppDelegate.h"

// 二重起動を防ぐ。すでに動いていれば、そちらを前に出して終わる。
static BOOL AnotherInstanceIsRunning(void)
{
    NSString *bundleId = [NSBundle mainBundle].bundleIdentifier;
    if (!bundleId.length) return NO;

    const pid_t self_pid = [NSProcessInfo processInfo].processIdentifier;
    for (NSRunningApplication *app in
         [NSRunningApplication runningApplicationsWithBundleIdentifier:bundleId]) {
        if (app.processIdentifier == self_pid) continue;
        [app activateWithOptions:NSApplicationActivateAllWindows];
        return YES;
    }
    return NO;
}

int main(int argc, const char *argv[])
{
    @autoreleasepool {
        if (AnotherInstanceIsRunning()) {
            NSLog(@"FastShot is already running — look for its icon in the menu bar.");
            return 0;
        }

        NSApplication *app = [NSApplication sharedApplication];
        FSAppDelegate *delegate = [[FSAppDelegate alloc] init];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
