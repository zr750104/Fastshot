#import "FSImageIO.h"
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UTCoreTypes.h>

BOOL FSCopyImageToPasteboard(CGImageRef image)
{
    if (!image) return NO;

    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:image];
    if (!rep) return NO;

    NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    NSData *tiff = [rep TIFFRepresentation];
    if (!png && !tiff) return NO;

    NSPasteboard *pb = [NSPasteboard generalPasteboard];
    [pb clearContents];

    // PNG を先に載せる。透過を保てるうえ、対応しているアプリが多い。
    // TIFF は「画像といえば TIFF」で見に来る古いアプリ向けの保険。
    NSMutableArray *types = [NSMutableArray array];
    if (png)  [types addObject:NSPasteboardTypePNG];
    if (tiff) [types addObject:NSPasteboardTypeTIFF];
    [pb declareTypes:types owner:nil];

    BOOL ok = NO;
    if (png)  ok = [pb setData:png  forType:NSPasteboardTypePNG]  || ok;
    if (tiff) ok = [pb setData:tiff forType:NSPasteboardTypeTIFF] || ok;
    return ok;
}

BOOL FSSavePng(CGImageRef image, NSString *path, NSError **error)
{
    if (error) *error = nil;
    if (!image || !path.length) {
        if (error) *error = [NSError errorWithDomain:@"FastShot" code:1
                                            userInfo:@{NSLocalizedDescriptionKey: @"no image or path"}];
        return NO;
    }

    NSURL *url = [NSURL fileURLWithPath:path];
    CGImageDestinationRef dest =
        CGImageDestinationCreateWithURL((__bridge CFURLRef)url,
                                        (__bridge CFStringRef)UTTypePNG.identifier, 1, NULL);
    if (!dest) {
        if (error) *error = [NSError errorWithDomain:@"FastShot" code:2
                                            userInfo:@{NSLocalizedDescriptionKey:
                                                [NSString stringWithFormat:@"cannot write to %@", path]}];
        return NO;
    }

    CGImageDestinationAddImage(dest, image, NULL);
    const BOOL ok = CGImageDestinationFinalize(dest);
    CFRelease(dest);

    if (!ok && error) {
        *error = [NSError errorWithDomain:@"FastShot" code:3
                                 userInfo:@{NSLocalizedDescriptionKey: @"PNG encoding failed"}];
    }
    return ok;
}

BOOL FSEnsureDirectory(NSString *dir)
{
    if (!dir.length) return NO;
    NSFileManager *fm = [NSFileManager defaultManager];
    BOOL isDir = NO;
    if ([fm fileExistsAtPath:dir isDirectory:&isDir]) return isDir;
    return [fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
}

BOOL FSIsWritableDirectory(NSString *dir)
{
    if (!FSEnsureDirectory(dir)) return NO;
    NSString *probe = [dir stringByAppendingPathComponent:
                       [NSString stringWithFormat:@".fastshot_probe_%u", arc4random()]];
    if (![[NSData data] writeToFile:probe atomically:YES]) return NO;
    [[NSFileManager defaultManager] removeItemAtPath:probe error:nil];
    return YES;
}

NSString *FSMakeTimestampPath(NSString *dir)
{
    NSDateFormatter *fmt = [[NSDateFormatter alloc] init];
    fmt.dateFormat = @"yyyy-MM-dd_HHmmss";
    fmt.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
    NSString *stamp = [fmt stringFromDate:[NSDate date]];

    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *path = [dir stringByAppendingPathComponent:
                      [NSString stringWithFormat:@"%@.png", stamp]];
    if (![fm fileExistsAtPath:path]) return path;

    for (int i = 2; i < 1000; ++i) {
        NSString *p = [dir stringByAppendingPathComponent:
                       [NSString stringWithFormat:@"%@_%d.png", stamp, i]];
        if (![fm fileExistsAtPath:p]) return p;
    }
    return path;
}
