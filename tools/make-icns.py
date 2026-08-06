#!/usr/bin/env python3
"""mac/FastShot.icns を生成する。

tools/make-icon.py と同じデザイン（角丸の青い四角 + 白いクロップマーク）を
macOS のアイコン一式として書き出し、iconutil で .icns にまとめる。

    python3 tools/make-icns.py
"""

import importlib.util
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "mac", "FastShot.icns")

# iconset に必要な名前と実寸
ENTRIES = [
    ("icon_16x16.png", 16),
    ("icon_16x16@2x.png", 32),
    ("icon_32x32.png", 32),
    ("icon_32x32@2x.png", 64),
    ("icon_128x128.png", 128),
    ("icon_128x128@2x.png", 256),
    ("icon_256x256.png", 256),
    ("icon_256x256@2x.png", 512),
    ("icon_512x512.png", 512),
    ("icon_512x512@2x.png", 1024),
]


def load_maker():
    """Windows 版のアイコン生成スクリプトを読み込んで、描画部分を借りる。"""
    path = os.path.join(HERE, "make-icon.py")
    spec = importlib.util.spec_from_file_location("make_icon", path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def main():
    if not shutil.which("iconutil"):
        print("iconutil が見つかりません（Xcode コマンドラインツールが要ります）", file=sys.stderr)
        return 1

    maker = load_maker()

    # 同じ実寸は一度だけ描いて使い回す（1024px は時間がかかるため）
    cache = {}
    with tempfile.TemporaryDirectory() as tmp:
        iconset = os.path.join(tmp, "FastShot.iconset")
        os.makedirs(iconset)

        for name, size in ENTRIES:
            if size not in cache:
                cache[size] = maker.png_encode(size, maker.render(size))
            with open(os.path.join(iconset, name), "wb") as f:
                f.write(cache[size])

        os.makedirs(os.path.dirname(OUT), exist_ok=True)
        subprocess.run(["iconutil", "-c", "icns", iconset, "-o", OUT], check=True)

    print(f"生成: {os.path.normpath(OUT)} ({os.path.getsize(OUT)/1024:.1f} KB)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
