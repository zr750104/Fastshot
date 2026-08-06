#!/bin/bash
# ============================================================
#  macOS 版 FastShot.app をビルドする。
#
#  Xcode プロジェクトは使わない。clang で直接コンパイルして
#  アプリケーションバンドルを組み立てるだけ。
#
#  使い方:  ./build-mac-app.sh
#  出力:    dist-mac/FastShot.app
#
#  必要なもの: Xcode コマンドラインツール（clang / codesign / iconutil）
# ============================================================
set -euo pipefail

cd "$(dirname "$0")"

APP="dist-mac/FastShot.app"
BIN="$APP/Contents/MacOS/FastShot"

# ScreenCaptureKit の SCScreenshotManager を使うため 14.0 以降が要る
MIN_MACOS="14.0"

SOURCES=(
    mac/main.m
    mac/FSConfig.m
    mac/FSImageIO.m
    mac/FSCapture.m
    mac/FSAnnot.m
    mac/FSIcons.m
    mac/FSOverlay.m
    mac/FSEditor.m
    mac/FSHotkey.m
    mac/FSUpdate.m
    mac/FSAppDelegate.m
)

FRAMEWORKS=(
    -framework Cocoa
    -framework ScreenCaptureKit
    -framework CoreMedia
    -framework CoreGraphics
    -framework ImageIO
    -framework UniformTypeIdentifiers
    -framework Carbon
)

# --- アイコン ------------------------------------------------
if [ ! -f mac/FastShot.icns ]; then
    echo "アイコンを生成中..."
    python3 tools/make-icns.py
fi

# --- ビルド --------------------------------------------------
rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"

echo "ビルド中..."
# -fobjc-arc      : 参照カウントは自動
# -arch x2        : Apple Silicon と Intel の両方で動く 1 個のバイナリ
clang \
    -fobjc-arc -O2 \
    -arch arm64 -arch x86_64 \
    -mmacosx-version-min="$MIN_MACOS" \
    -Wall -Wno-unused-parameter \
    -Imac \
    "${SOURCES[@]}" \
    "${FRAMEWORKS[@]}" \
    -o "$BIN"

# --- バンドルを組み立てる ------------------------------------
cp mac/Info.plist "$APP/Contents/Info.plist"
cp mac/FastShot.icns "$APP/Contents/Resources/FastShot.icns"
printf 'APPLFSht' > "$APP/Contents/PkgInfo"

# --- 署名 ----------------------------------------------------
# 配布用の証明書は使わない ad-hoc 署名。
# 画面収録の許可はこの署名で識別されるため、ビルドし直すと
# 「許可し直し」を求められることがある。
codesign --force --deep --sign - "$APP" 2>/dev/null || {
    echo " [注意] 署名に失敗しました。動きますが、許可の記憶が残りにくくなります。"
}

echo
echo "============================================================"
echo " 出力: $(pwd)/$APP"
file "$BIN" | sed 's/^/ /'
echo "============================================================"
echo " 初回は「システム設定 ▸ プライバシーとセキュリティ ▸ 画面収録」で"
echo " FastShot を許可してください。"
echo
echo " 実行:        open $APP"
echo " インストール: cp -R $APP /Applications/"
