#import "FSUpdate.h"

@implementation FSUpdateInfo
@end

// "1.2.10" > "1.2.9" のように数として比べる
static NSComparisonResult CompareVersions(NSString *a, NSString *b)
{
    NSArray<NSString *> *xs = [a componentsSeparatedByString:@"."];
    NSArray<NSString *> *ys = [b componentsSeparatedByString:@"."];
    const NSUInteger n = MAX(xs.count, ys.count);
    for (NSUInteger i = 0; i < n; ++i) {
        const int x = (i < xs.count) ? xs[i].intValue : 0;
        const int y = (i < ys.count) ? ys[i].intValue : 0;
        if (x != y) return (x < y) ? NSOrderedAscending : NSOrderedDescending;
    }
    return NSOrderedSame;
}

// ごく単純な ini の読み取り（節はひとつしか無い前提）
static NSString *IniValue(NSString *text, NSString *key)
{
    for (NSString *raw in [text componentsSeparatedByCharactersInSet:
                           [NSCharacterSet newlineCharacterSet]]) {
        NSString *line = [raw stringByTrimmingCharactersInSet:
                          [NSCharacterSet whitespaceCharacterSet]];
        if (!line.length || [line hasPrefix:@";"] || [line hasPrefix:@"["]) continue;
        const NSRange eq = [line rangeOfString:@"="];
        if (eq.location == NSNotFound) continue;
        NSString *k = [[line substringToIndex:eq.location]
                        stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
        if ([k caseInsensitiveCompare:key] != NSOrderedSame) continue;
        return [[line substringFromIndex:NSMaxRange(eq)]
                    stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    }
    return nil;
}

@implementation FSUpdate

+ (void)checkURL:(NSString *)urlString
      completion:(void (^)(FSUpdateInfo *, NSString *))done
{
    NSURL *url = urlString.length ? [NSURL URLWithString:urlString] : nil;
    if (!url) {
        done(nil, @"no update source is configured");
        return;
    }

    NSURLRequest *req = [NSURLRequest requestWithURL:url
                                         cachePolicy:NSURLRequestReloadIgnoringLocalCacheData
                                     timeoutInterval:15];

    NSURLSessionDataTask *task = [[NSURLSession sharedSession] dataTaskWithRequest:req
        completionHandler:^(NSData *data, NSURLResponse *resp, NSError *err) {
        NSString *error = nil;
        FSUpdateInfo *info = nil;

        if (err) {
            error = err.localizedDescription;
        } else {
            NSString *text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
            if (!text) text = [[NSString alloc] initWithData:data encoding:NSASCIIStringEncoding];
            if (!text.length) {
                error = @"the manifest could not be read";
            } else {
                // mac 用の記述があればそちらを優先する
                NSString *version = IniValue(text, @"macVersion") ?: IniValue(text, @"version");
                NSString *link    = IniValue(text, @"macUrl")     ?: IniValue(text, @"url");
                if (!version.length) {
                    error = @"the manifest has no version";
                } else {
                    info = [[FSUpdateInfo alloc] init];
                    info.version = version;
                    info.url     = link ?: @"";
                    info.notes   = IniValue(text, @"notes") ?: @"";
                    info.newer   = CompareVersions(FASTSHOT_VERSION, version) == NSOrderedAscending;
                }
            }
        }

        dispatch_async(dispatch_get_main_queue(), ^{ done(info, error); });
    }];
    [task resume];
}

@end
