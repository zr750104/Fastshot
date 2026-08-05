#!/bin/bash
# ============================================================
#  macOS 上で Windows 用 FastShot.exe をクロスビルドする。
#
#  Windows も Visual Studio も不要。llvm-mingw（clang + MinGW-w64）を
#  ツールチェーン置き場に展開して使う。システムには何もインストールしない。
#
#  使い方:  ./build-mac.sh
#  出力:    dist/FastShot.exe
# ============================================================
set -euo pipefail

cd "$(dirname "$0")"

# ツールチェーンの置き場（消せば完全に元通り）
TOOLDIR="${FASTSHOT_TOOLDIR:-$HOME/.local/llvm-mingw}"
RELEASE="20260616"
NAME="llvm-mingw-${RELEASE}-ucrt-macos-universal"
TC="$TOOLDIR/$NAME/bin"

# --- ツールチェーンが無ければ取得 ----------------------------
if [ ! -x "$TC/x86_64-w64-mingw32-g++" ]; then
    echo "llvm-mingw が見つかりません。取得します（約116MB）..."
    mkdir -p "$TOOLDIR"
    URL="https://github.com/mstorsjo/llvm-mingw/releases/download/${RELEASE}/${NAME}.tar.xz"
    curl -sSL --max-time 900 -o "$TOOLDIR/$NAME.tar.xz" "$URL"
    tar xf "$TOOLDIR/$NAME.tar.xz" -C "$TOOLDIR"
    rm -f "$TOOLDIR/$NAME.tar.xz"
    echo "展開しました: $TOOLDIR/$NAME"
fi

CXX="$TC/x86_64-w64-mingw32-g++"
RC="$TC/x86_64-w64-mingw32-windres"
mkdir -p dist build

# アイコンが無ければ生成する（exe に埋め込むため）
if [ ! -f assets/app.ico ]; then python3 tools/make-icon.py; fi

echo "リソースをコンパイル中..."
"$RC" app.rc -O coff -o build/app.res.o

echo "ビルド中..."
# -municode      : wWinMain をエントリポイントにする
# -mwindows      : GUI サブシステム（コンソール窓を出さない）
# -static*       : MinGW ランタイム DLL を同梱不要にする
# -Wno-unknown-pragmas : #pragma comment(lib) は MSVC 用なので無視させる
"$CXX" \
    -std=c++17 -O2 -municode -mwindows \
    -DUNICODE -D_UNICODE \
    -Wall -Wno-unknown-pragmas \
    src/main.cpp src/overlay.cpp src/editor.cpp src/annot.cpp src/capture.cpp src/imageio.cpp src/config.cpp src/appicon.cpp src/hotkeydlg.cpp src/update.cpp \
    build/app.res.o \
    -o dist/FastShot.exe \
    -lgdi32 -luser32 -lshell32 -lole32 -luuid \
    -lmsimg32 -lwindowscodecs -lcomctl32 -lshlwapi -lwininet \
    -static -static-libgcc -static-libstdc++

echo
echo "============================================================"
echo " 出力: $(pwd)/dist/FastShot.exe"
file dist/FastShot.exe
echo "============================================================"

# --- 配布用フォルダへ複製 ------------------------------------
# ビルドのたびに OneDrive 側も最新にしておく
SHARE="/Users/hh-m4mini/OneDrive/software development"
if [ -d "$SHARE" ]; then
    cp -f dist/FastShot.exe "$SHARE/" && echo " 複製: $SHARE/FastShot.exe"
    [ -f dist/latest.ini ] && cp -f dist/latest.ini "$SHARE/" && echo " 複製: $SHARE/latest.ini"
else
    echo " [注意] 複製先が見つかりません: $SHARE"
fi

echo "============================================================"
echo " Windows にコピーして実行してください（インストール不要）。"
