"""Checks that every relative link in the repo's tracked Markdown files points
at a file or directory that exists. Absolute paths and targets git ignores
(build output such as .pio/) are local to one machine and are skipped. Prints
`file:line: target` per broken link and exits 1 if there are any. Run from
anywhere:
    python3 tools/check_links.py
"""

import os
import posixpath
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

LINK = re.compile(r"!?\[[^\]]*\]\(\s*(<[^>]*>|[^)\s]+)")
CODE_SPAN = re.compile(r"`+[^`]*`+")
EXTERNAL = re.compile(r"^[a-zA-Z][a-zA-Z0-9+.-]*:")


def broken_links(path, text, exists, ignored=lambda _p: False):
    """(line, target) for each relative link in `text` (the Markdown file at
    repo-relative `path`) whose target fails `exists(repo-relative path)` and
    is not `ignored`."""
    found = []
    in_fence = False
    for number, line in enumerate(text.splitlines(), 1):
        if line.lstrip().startswith(("```", "~~~")):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        for match in LINK.finditer(CODE_SPAN.sub("", line)):
            target = match.group(1).strip("<>")
            if EXTERNAL.match(target) or target.startswith(("#", "/")):
                continue
            file_part = target.split("#", 1)[0]
            resolved = posixpath.normpath(posixpath.join(posixpath.dirname(path), file_part))
            if not exists(resolved) and not ignored(resolved):
                found.append((number, target))
    return found


def main():
    files = subprocess.run(["git", "ls-files", "*.md"], cwd=ROOT, capture_output=True,
                           text=True, check=True).stdout.splitlines()
    exists = lambda p: os.path.exists(os.path.join(ROOT, p))  # noqa: E731
    ignored = lambda p: subprocess.run(["git", "check-ignore", "-q", "--no-index", p],  # noqa: E731
                                       cwd=ROOT).returncode == 0
    bad = 0
    for path in files:
        with open(os.path.join(ROOT, path), encoding="utf-8") as f:
            for number, target in broken_links(path, f.read(), exists, ignored):
                print(f"{path}:{number}: {target}")
                bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
