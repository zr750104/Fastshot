// 更新の確認
//
// Windows 版と同じ latest.ini を読む。
//   [fastshot]
//   version=1.2.0
//   url=.../FastShot.exe
//   notes=変更点
//   macVersion=1.2.0     ; mac 版があるときだけ
//   macUrl=.../FastShot-mac.zip
//
// mac 版は「取ってきて自分自身を置き換える」ことはしない。
// 署名の無いアプリが自分を書き換える動きは Gatekeeper とも相性が悪く、
// 何より利用者から見て何が起きたのか分からないため。
// 新しい版があれば知らせて、配布先をブラウザで開くだけにしてある。
#import "FSCommon.h"

@interface FSUpdateInfo : NSObject
@property (nonatomic, copy) NSString *version;
@property (nonatomic, copy) NSString *url;
@property (nonatomic, copy) NSString *notes;
@property (nonatomic) BOOL newer;
@end

@interface FSUpdate : NSObject

// 通信は裏で行い、結果は主スレッドで返す
+ (void)checkURL:(NSString *)urlString
      completion:(void (^)(FSUpdateInfo *info, NSString *error))done;

@end
