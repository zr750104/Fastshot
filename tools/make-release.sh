#!/bin/bash
# ============================================================
#  GitHub Releases 用の latest.ini を生成する。
#
#  使い方:
#     ./tools/make-release.sh <owner>/<repo> ["変更点の説明"]
#
#  例:
#     ./tools/make-release.sh yourname/fastshot "Added highlighter and eraser."
#
#  バージョンは src/update.h の FASTSHOT_VERSION から自動で拾うので、
#  版を上げるときはそちらを書き換えてから実行してください。
# ============================================================
set -euo pipefail

cd "$(dirname "$0")/.."

REPO="${1:-}"
NOTES="${2:-}"

if [ -z "$REPO" ]; then
    echo "使い方: ./tools/make-release.sh <owner>/<repo> [\"変更点\"]"
    exit 1
fi

# src/update.h から現在のバージョンを取り出す
VERSION=$(grep -o '#define FASTSHOT_VERSION L"[^"]*"' src/update.h | sed 's/.*L"\(.*\)"/\1/')
if [ -z "$VERSION" ]; then
    echo "[エラー] src/update.h からバージョンを取得できませんでした。"
    exit 1
fi

# owner/repo の形式か軽く確認する
case "$REPO" in
    */*) ;;
    *)
        echo "[エラー] リポジトリは <owner>/<repo> の形式で指定してください。"
        echo "         例: ./tools/make-release.sh taro-yamada/fastshot"
        exit 1
        ;;
esac

# リポジトリに直接置いた dist/ を配布元にする。
# リリースを作らなくても、git push だけで更新が配れる。
BASE="https://raw.githubusercontent.com/${REPO}/main/dist"

mkdir -p dist

# アップロードする exe が揃っているか確認する
if [ ! -f dist/FastShot.exe ]; then
    echo "[注意] dist/FastShot.exe がありません。"
    echo "       先に ./build-mac.sh を実行してビルドしてください。"
    echo "       （latest.ini だけは生成します）"
    echo ""
fi
# GetPrivateProfileString で読むので ASCII / CRLF で書く
{
    printf '[fastshot]\r\n'
    printf 'version=%s\r\n' "$VERSION"
    printf 'url=%s/FastShot.exe\r\n' "$BASE"
    if [ -n "$NOTES" ]; then
        printf 'notes=%s\r\n' "$NOTES"
    fi
} > dist/latest.ini

echo "============================================================"
echo " 生成: dist/latest.ini"
echo "------------------------------------------------------------"
cat dist/latest.ini
echo "------------------------------------------------------------"
echo " 次の手順:"
echo "   1. GitHub で公開リポジトリ ${REPO} を作る（既にあれば省略）"
echo "   2. Releases > Draft a new release でタグ v${VERSION} を作成"
echo "   3. 添付ファイルに次の 2 つをアップロード"
echo "        dist/FastShot.exe   （ファイル名はこのまま。変えると更新が壊れます）"
echo "        dist/latest.ini"
echo "   4. Publish release"
echo ""
echo " 各PCの config.ini には次を設定:"
echo "   [update]"
echo "   url=${BASE}/latest.ini"
echo "   checkOnStartup=1"
echo "============================================================"

# アップロード用のフォルダを Finder で開く（次の作業がドラッグ＆ドロップのため）
if command -v open >/dev/null 2>&1; then
    open dist
    echo ""
    echo " dist フォルダを Finder で開きました。"
    echo " ここから FastShot.exe と latest.ini をブラウザにドラッグしてください。"
fi
