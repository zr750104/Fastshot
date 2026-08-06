// クリップボードと PNG 保存
#import "FSCommon.h"

// ペーストボード（クリップボード）へ置く。
// PNG と TIFF の両方を載せるので、貼り付け先を選ばない。
BOOL FSCopyImageToPasteboard(CGImageRef image);

// PNG として書き出す。失敗した理由は error に入る。
BOOL FSSavePng(CGImageRef image, NSString *path, NSError **error);

// 無ければ作る
BOOL FSEnsureDirectory(NSString *dir);

// 実際に書き込めるか（一時ファイルを作って確かめる）
BOOL FSIsWritableDirectory(NSString *dir);

// 2026-08-06_143022.png 形式のパス。同じ秒に複数撮ったら連番を足す。
NSString *FSMakeTimestampPath(NSString *dir);
