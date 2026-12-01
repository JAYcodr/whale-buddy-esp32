#!/usr/bin/env python3
"""文档链接巡检：现役文档里的相对链接与图片必须真实存在。

为什么有这个门禁：文档搬家（任务书进 docs/archive/、改文件名）之后，断链不会报错，
只会让下一个接手的人（或 AI）点出一串 404、然后自己猜路径。这一条把它变成红灯。

范围：仓库根 `*.md`、`docs/**/*.md`（排除 `docs/archive/**` 与 `docs/upstream/**`）、
`host-plugin/*.md`。归档文档按规矩不再维护，不校验；第三方库的 README 不校验。

只查文件是否存在：`#锚点` 不校验（GitHub 的锚点是渲染期生成的，本地算不准），
外链 / 绝对路径也不校验。
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

LINK_RE = re.compile(r"\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")
IMG_RE = re.compile(r"<img[^>]+src=\"([^\"]+)\"")
SKIP_DIRS = {
    "docs/archive",
    "docs/upstream",
    "lib",
    "node_modules",
    "attic/p0_demo",
}
SKIP_PATH_RE = re.compile(r"(^|/)node_modules/|(^|/)\.git/")


def targets():
    found = []
    for dirpath, dirnames, filenames in os.walk(ROOT):
        rel_dir = os.path.relpath(dirpath, ROOT)
        rel_dir = "" if rel_dir == "." else rel_dir
        dirnames[:] = sorted(
            d for d in dirnames
            if d not in {".git", "node_modules", ".pio", ".venv-shot", "build", "out",
                         "recordings", ".workbuddy", "data", "design-preview", "src",
                         "assets", "deploy", "tools"}
        )
        if any(rel_dir == s or rel_dir.startswith(s + "/") for s in ("docs/upstream", "lib")):
            continue
        for name in sorted(filenames):
            if not name.endswith(".md"):
                continue
            rel = os.path.join(rel_dir, name) if rel_dir else name
            if SKIP_PATH_RE.search(rel):
                continue
            # 只收：仓库根、docs/（去掉 archive/upstream）、host-plugin/、attic/；
            # 例外：docs/archive/README.md 是归档目录的索引，本身仍要维护。
            if rel in ("docs/archive/README.md",) or rel_dir in ("", "docs", "host-plugin", "attic"):
                found.append(rel)
    return found


def main() -> int:
    bad = []
    files = targets()
    for rel in files:
        path = os.path.join(ROOT, rel)
        with open(path, encoding="utf-8") as f:
            text = f.read()
        base = os.path.dirname(path)
        refs = [m.group(1) for m in LINK_RE.finditer(text)]
        refs += [m.group(1) for m in IMG_RE.finditer(text)]
        for url in refs:
            if re.match(r"^[a-zA-Z][a-zA-Z0-9+.-]*:", url):  # http: mailto: …
                continue
            target = url.split("#", 1)[0].split("?", 1)[0]
            if not target or target.startswith("/"):
                continue
            resolved = os.path.normpath(os.path.join(base, target))
            if not os.path.exists(resolved):
                bad.append(f"{rel}: {url}")

    if bad:
        print("FAIL: 现役文档里有断链（改了文件名 / 搬了目录就一起改链接）")
        for row in bad:
            print("  " + row)
        return 1
    print(f"{len(files)} 份现役文档，链接全部有效")
    return 0


if __name__ == "__main__":
    sys.exit(main())
