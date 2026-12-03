#!/bin/bash
# ============================================================
#  Compiler Explorer (godbolt.org) の MSVC を使って、
#  Windows 環境なしにコンパイル検証を行う。
#
#  使い方:  ./tools/check-msvc.sh  [/W4 など追加オプション]
#
#  仕組み: Compiler Explorer は 1 ファイルしか受け付けないので、
#          ローカルの #include "..." を再帰展開して 1 翻訳単位に
#          まとめてから送信する。
#
#  注意:   ソースコードは godbolt.org に送信されます。
#          共有リンクは作らないので公開はされませんが、
#          外部サービスに送る点は認識しておいてください。
#          リンクは検証されません（コンパイルのみ）。
# ============================================================
set -u

CC_ID="vcpp_v19_latest_x64"
BASE_ARGS="/std:c++17 /EHsc /utf-8 /DUNICODE /D_UNICODE /c"
EXTRA_ARGS="${1:-/W4}"

cd "$(dirname "$0")/.." || exit 1
# macOS の mktemp -d は TMPDIR を無視することがあるので、置き場所を明示する
WORK="$(mktemp -d "${TMPDIR:-/tmp}/fastshot-check.XXXXXX")" || exit 1
trap 'rm -rf "$WORK"' EXIT

# --- ローカルヘッダを再帰展開して 1 翻訳単位にする ---------
cat > "$WORK/tu.py" <<'PY'
import os, re, sys

def expand(path, seen):
    real = os.path.realpath(path)
    if real in seen:
        return ""                      # #pragma once 相当
    seen.add(real)
    out, base = [], os.path.dirname(path)
    for line in open(path, encoding="utf-8").read().splitlines():
        m = re.match(r'\s*#\s*include\s*"([^"]+)"', line)
        if m:
            inc = os.path.join(base, m.group(1))
            if os.path.exists(inc):
                out.append(expand(inc, seen))
                continue
        if re.match(r'\s*#\s*pragma\s+once', line):
            continue
        out.append(line)
    return "\n".join(out)

print(expand(sys.argv[1], set()))
PY

cat > "$WORK/mk.py" <<'PY'
import json, sys
print(json.dumps({
    "source": open(sys.argv[1], encoding="utf-8").read(),
    "options": {
        "userArguments": sys.argv[2],
        "filters": {"execute": False, "binary": False},
        "compilerOptions": {"skipAsm": True},
    },
    "lang": "c++",
}))
PY

cat > "$WORK/rep.py" <<'PY'
import json, sys
r = json.load(open(sys.argv[1]))
msgs = [l["text"] for l in (r.get("stdout") or []) if "<source>" in l.get("text", "")]
code = r.get("code")
print(f"  exit={code}  診断={len(msgs)}")
for m in msgs[:40]:
    print("   ", m)
sys.exit(1 if code != 0 else 0)
PY

FAILED=0
for f in config capture imageio annot appicon hotkeydlg update overlay editor main; do
    echo "=== $f.cpp ==="
    python3 "$WORK/tu.py" "src/$f.cpp" > "$WORK/tu.cpp" || { echo "  展開失敗"; FAILED=1; continue; }
    python3 "$WORK/mk.py" "$WORK/tu.cpp" "$BASE_ARGS $EXTRA_ARGS" > "$WORK/req.json"

    if ! curl -sS --max-time 180 -X POST \
            -H "Content-Type: application/json" -H "Accept: application/json" \
            --data @"$WORK/req.json" \
            "https://godbolt.org/api/compiler/$CC_ID/compile" > "$WORK/res.json"; then
        echo "  通信失敗"
        FAILED=1
        continue
    fi
    python3 "$WORK/rep.py" "$WORK/res.json" || FAILED=1
done

echo
if [ "$FAILED" -eq 0 ]; then
    echo "すべての翻訳単位が MSVC ($CC_ID) でコンパイルに成功しました。"
else
    echo "エラーが残っています。上の診断を確認してください。"
fi
exit "$FAILED"
