#import "FSConfig.h"

// ---------------------------------------------------------------- ini の読み書き
//
// GetPrivateProfileString / WritePrivateProfileString の代わり。
// 知らない行（コメントや将来の項目）はそのまま残して書き戻す。

@interface FSIni : NSObject {
    NSMutableArray<NSMutableString *> *_lines;
}
- (instancetype)initWithPath:(NSString *)path;
- (NSString *)stringFor:(NSString *)section key:(NSString *)key def:(NSString *)def;
- (int)intFor:(NSString *)section key:(NSString *)key def:(int)def;
- (void)set:(NSString *)section key:(NSString *)key value:(NSString *)value;
- (BOOL)writeTo:(NSString *)path;
@end

@implementation FSIni

- (instancetype)initWithPath:(NSString *)path
{
    if (!(self = [super init])) return nil;
    _lines = [NSMutableArray array];
    NSString *text = path ? [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil] : nil;
    if (text) {
        for (NSString *l in [text componentsSeparatedByCharactersInSet:[NSCharacterSet newlineCharacterSet]])
            [_lines addObject:[NSMutableString stringWithString:l]];
    }
    return self;
}

// 行が [section] ならその名前、そうでなければ nil
static NSString *SectionOf(NSString *line)
{
    NSString *t = [line stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    if (t.length >= 2 && [t hasPrefix:@"["] && [t hasSuffix:@"]"])
        return [[t substringWithRange:NSMakeRange(1, t.length - 2)]
                    stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    return nil;
}

// 行が key=value ならキー名、そうでなければ nil
static NSString *KeyOf(NSString *line, NSString **outValue)
{
    NSString *t = [line stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    if (t.length == 0 || [t hasPrefix:@";"] || [t hasPrefix:@"#"] || [t hasPrefix:@"["]) return nil;
    NSRange eq = [t rangeOfString:@"="];
    if (eq.location == NSNotFound) return nil;
    if (outValue) {
        *outValue = [[t substringFromIndex:NSMaxRange(eq)]
                        stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    }
    return [[t substringToIndex:eq.location]
                stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
}

- (NSString *)stringFor:(NSString *)section key:(NSString *)key def:(NSString *)def
{
    NSString *cur = nil;
    for (NSMutableString *line in _lines) {
        NSString *s = SectionOf(line);
        if (s) { cur = s; continue; }
        if (![cur isEqualToString:section]) continue;
        NSString *value = nil;
        NSString *k = KeyOf(line, &value);
        if (k && [k caseInsensitiveCompare:key] == NSOrderedSame) return value;
    }
    return def;
}

- (int)intFor:(NSString *)section key:(NSString *)key def:(int)def
{
    NSString *s = [self stringFor:section key:key def:nil];
    if (!s.length) return def;
    return s.intValue;
}

- (void)set:(NSString *)section key:(NSString *)key value:(NSString *)value
{
    NSString *cur = nil;
    NSInteger sectionEnd = -1;     // その節の最後の行の次
    for (NSUInteger i = 0; i < _lines.count; ++i) {
        NSMutableString *line = _lines[i];
        NSString *s = SectionOf(line);
        if (s) {
            if ([cur isEqualToString:section]) sectionEnd = (NSInteger)i;   // 次の節に入った
            cur = s;
            continue;
        }
        if (![cur isEqualToString:section]) continue;
        NSString *k = KeyOf(line, NULL);
        if (k && [k caseInsensitiveCompare:key] == NSOrderedSame) {
            [line setString:[NSString stringWithFormat:@"%@=%@", key, value]];
            return;
        }
    }

    NSString *entry = [NSString stringWithFormat:@"%@=%@", key, value];

    if (sectionEnd >= 0) {         // 節はあるがキーが無い → 節の末尾に足す
        [_lines insertObject:[NSMutableString stringWithString:entry] atIndex:(NSUInteger)sectionEnd];
        return;
    }
    if ([cur isEqualToString:section]) {   // 最後の節が対象
        [_lines addObject:[NSMutableString stringWithString:entry]];
        return;
    }
    // 節ごと無い
    if (_lines.count && ((NSString *)_lines.lastObject).length)
        [_lines addObject:[NSMutableString string]];
    [_lines addObject:[NSMutableString stringWithFormat:@"[%@]", section]];
    [_lines addObject:[NSMutableString stringWithString:entry]];
}

- (BOOL)writeTo:(NSString *)path
{
    if (!path.length) return NO;
    NSMutableString *out = [NSMutableString string];
    for (NSString *l in _lines) [out appendFormat:@"%@\n", l];
    // 末尾の空行が増え続けないように削る
    while ([out hasSuffix:@"\n\n"]) [out deleteCharactersInRange:NSMakeRange(out.length - 1, 1)];
    return [out writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

@end

// ---------------------------------------------------------------- FSConfig

@implementation FSConfig

- (instancetype)init
{
    if (!(self = [super init])) return nil;
    _hotkeyMods     = FSModControl | FSModOption;   // ⌃⌥S
    _hotkeyVk       = 'S';
    _saveDir        = [[self class] defaultSaveDir];
    _autoSave       = YES;
    _autoCopy       = YES;
    _liveCopy       = YES;
    _updateUrl      = @"";
    // mac 版の配布物はまだ無いので、既定では通信しない
    _checkOnStartup = NO;
    _penColor       = FSColorMake(255, 60, 60);
    _penWidth       = 3;
    _textSize       = 20;
    return self;
}

+ (NSString *)defaultSaveDir
{
    NSArray *dirs = NSSearchPathForDirectoriesInDomains(NSPicturesDirectory, NSUserDomainMask, YES);
    NSString *pics = dirs.firstObject ?: [NSHomeDirectory() stringByAppendingPathComponent:@"Pictures"];
    return [pics stringByAppendingPathComponent:@"Screenshots"];
}

+ (NSString *)appSupportDir
{
    NSArray *dirs = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES);
    NSString *base = dirs.firstObject ?: [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support"];
    NSString *dir = [base stringByAppendingPathComponent:@"FastShot"];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES
                                              attributes:nil error:nil];
    return dir;
}

+ (NSString *)configPath
{
    return [[self appSupportDir] stringByAppendingPathComponent:@"config.ini"];
}

- (void)load
{
    NSString *path = [[self class] configPath];
    if (![[NSFileManager defaultManager] fileExistsAtPath:path]) {
        [self save];      // 初回は既定値をそのまま書き出しておく（手で直せるように）
        return;
    }

    FSIni *ini = [[FSIni alloc] initWithPath:path];

    self.hotkeyMods = (NSUInteger)[ini intFor:@"hotkey" key:@"mods" def:(int)self.hotkeyMods];
    self.hotkeyVk   = (NSUInteger)[ini intFor:@"hotkey" key:@"vk"   def:(int)self.hotkeyVk];

    NSString *dir = [ini stringFor:@"save" key:@"dir" def:nil];
    if (dir.length) self.saveDir = [dir stringByExpandingTildeInPath];

    self.autoSave = [ini intFor:@"save" key:@"autoSave" def:self.autoSave ? 1 : 0] != 0;
    self.autoCopy = [ini intFor:@"save" key:@"autoCopy" def:self.autoCopy ? 1 : 0] != 0;
    self.liveCopy = [ini intFor:@"save" key:@"liveCopy" def:self.liveCopy ? 1 : 0] != 0;

    self.updateUrl      = [ini stringFor:@"update" key:@"url" def:@""] ?: @"";
    self.checkOnStartup = [ini intFor:@"update" key:@"checkOnStartup" def:self.checkOnStartup ? 1 : 0] != 0;

    FSColor c = self.penColor;
    c.r = FSClampI([ini intFor:@"pen" key:@"r" def:c.r], 0, 255);
    c.g = FSClampI([ini intFor:@"pen" key:@"g" def:c.g], 0, 255);
    c.b = FSClampI([ini intFor:@"pen" key:@"b" def:c.b], 0, 255);
    self.penColor = c;

    self.penWidth = FSClampI([ini intFor:@"pen" key:@"width"    def:self.penWidth], 1, 32);
    self.textSize = FSClampI([ini intFor:@"pen" key:@"textSize" def:self.textSize], 8, 96);
}

- (void)save
{
    NSString *path = [[self class] configPath];
    FSIni *ini = [[FSIni alloc] initWithPath:path];

    [ini set:@"hotkey" key:@"mods" value:[NSString stringWithFormat:@"%lu", (unsigned long)self.hotkeyMods]];
    [ini set:@"hotkey" key:@"vk"   value:[NSString stringWithFormat:@"%lu", (unsigned long)self.hotkeyVk]];

    [ini set:@"save" key:@"dir"      value:self.saveDir ?: @""];
    [ini set:@"save" key:@"autoSave" value:self.autoSave ? @"1" : @"0"];
    [ini set:@"save" key:@"autoCopy" value:self.autoCopy ? @"1" : @"0"];
    [ini set:@"save" key:@"liveCopy" value:self.liveCopy ? @"1" : @"0"];

    [ini set:@"update" key:@"url"            value:self.updateUrl ?: @""];
    [ini set:@"update" key:@"checkOnStartup" value:self.checkOnStartup ? @"1" : @"0"];

    [ini set:@"pen" key:@"r"        value:[NSString stringWithFormat:@"%d", self.penColor.r]];
    [ini set:@"pen" key:@"g"        value:[NSString stringWithFormat:@"%d", self.penColor.g]];
    [ini set:@"pen" key:@"b"        value:[NSString stringWithFormat:@"%d", self.penColor.b]];
    [ini set:@"pen" key:@"width"    value:[NSString stringWithFormat:@"%d", self.penWidth]];
    [ini set:@"pen" key:@"textSize" value:[NSString stringWithFormat:@"%d", self.textSize]];

    [ini writeTo:path];
}

// ---------------------------------------------------------------- 表示名

+ (NSString *)keyNameForVk:(NSUInteger)vk
{
    switch (vk) {
    case 0x08: return @"⌫";
    case 0x09: return @"⇥";
    case 0x0D: return @"↩";
    case 0x1B: return @"⎋";
    case 0x20: return @"Space";
    case 0x21: return @"⇞";
    case 0x22: return @"⇟";
    case 0x23: return @"End";
    case 0x24: return @"Home";
    case 0x25: return @"←";
    case 0x26: return @"↑";
    case 0x27: return @"→";
    case 0x28: return @"↓";
    case 0x2C: return @"Print";
    case 0x2D: return @"Insert";
    case 0x2E: return @"⌦";
    case 0xBC: return @",";
    case 0xBE: return @".";
    case 0xBF: return @"/";
    case 0xBA: return @";";
    case 0xDE: return @"'";
    case 0xDB: return @"[";
    case 0xDD: return @"]";
    case 0xDC: return @"\\";
    case 0xC0: return @"`";
    case 0xBD: return @"-";
    case 0xBB: return @"=";
    default: break;
    }
    if (vk >= 0x70 && vk <= 0x7B) return [NSString stringWithFormat:@"F%lu", (unsigned long)(vk - 0x6F)];
    if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'))
        return [NSString stringWithFormat:@"%c", (char)vk];
    return [NSString stringWithFormat:@"(%lu)", (unsigned long)vk];
}

+ (NSString *)displayStringForMods:(NSUInteger)mods vk:(NSUInteger)vk
{
    NSMutableString *s = [NSMutableString string];
    // Mac の慣習の並び: ⌃ ⌥ ⇧ ⌘
    if (mods & FSModControl) [s appendString:@"⌃"];
    if (mods & FSModOption)  [s appendString:@"⌥"];
    if (mods & FSModShift)   [s appendString:@"⇧"];
    if (mods & FSModCommand) [s appendString:@"⌘"];
    [s appendString:[self keyNameForVk:vk]];
    return s;
}

- (NSString *)hotkeyDisplayString
{
    return [[self class] displayStringForMods:self.hotkeyMods vk:self.hotkeyVk];
}

@end
