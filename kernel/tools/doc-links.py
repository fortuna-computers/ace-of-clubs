#!/usr/bin/env python3
"""Checks the links of doc/ (DOCUMENTATION.md, "Tree"). Standard library only.

Prints `file:line: message` for each problem and exits 1 if there is any:
  1. a relative link (page, image, `page#anchor`, `#anchor`) to a file that does not exist;
  2. an `#anchor` that matches no heading of the target page (GitHub's slugs, the ones
     sdk/ui/view/view_markdown.c makes: duplicates get -1, -2);
  3. a page (not README.md) that its folder's README.md does not link, or that
     doc/README.md does not link (the generated Lua manual's pages are exempt);
  4. two pages with the same file name (README.md excepted).
Links in code blocks and inline code are ignored, and so are http(s) and mailto links.

    doc-links.py [--doc DIR] [--self-test]
"""
import argparse, os, re, sys, tempfile

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
HEAD = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")
LINK = re.compile(r"!?\[(?:[^\]\\]|\\.)*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")
FENCE = re.compile(r"^\s*(```|~~~)")
INLINE_CODE = re.compile(r"`+[^`\n]*`+")
MANUAL = os.path.join("developer", "lua", "manual")


def slug(text):
    """GitHub's slug (as lua-manual.py and view_markdown.c make it): non-ASCII stays."""
    out = []
    for ch in text:
        if "A" <= ch <= "Z":
            out.append(ch.lower())
        elif "a" <= ch <= "z" or "0" <= ch <= "9" or ch in "-_" or ord(ch) >= 0x80:
            out.append(ch)
        elif ch == " ":
            out.append("-")
    return "".join(out)


def plain(heading):
    """A heading's text without its Markdown: links keep their label, emphasis goes."""
    t = re.sub(r"!?\[([^\]]*)\]\([^)]*\)", r"\1", heading)
    return t.replace("*", "").replace("`", "")


def scan(path):
    """(links, anchors) of a page: [(line, target)] and the set of heading slugs."""
    links, slugs, used = [], set(), set()
    infence = False
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.rstrip("\n")
            if FENCE.match(line):
                infence = not infence
                continue
            if infence:
                continue
            h = HEAD.match(line)
            if h:
                base = slug(plain(h.group(2)))
                s, k = base, 0
                while s in used:
                    k += 1
                    s = "%s-%d" % (base, k)
                used.add(s)
                slugs.add(s)
            for m in LINK.finditer(INLINE_CODE.sub("", line)):
                links.append((n, m.group(1)))
    return links, slugs


def pages(doc):
    for d, _, files in sorted(os.walk(doc)):
        for f in sorted(files):
            if f.endswith(".md"):
                yield os.path.join(d, f)


def check(doc):
    problems = []
    rel = lambda p: os.path.relpath(p, doc)
    info = {p: scan(p) for p in pages(doc)}
    linked = {}                       # page -> set of the pages it links (no anchors)
    for p, (links, _) in info.items():
        out = linked.setdefault(p, set())
        for n, target in links:
            if re.match(r"[a-z][a-z0-9+.-]*:", target):   # http:, mailto:, ...
                continue
            path, _, anchor = target.partition("#")
            dest = os.path.normpath(os.path.join(os.path.dirname(p), path)) if path else p
            if not os.path.exists(dest):
                problems.append("%s:%d: no such file: %s" % (rel(p), n, target))
                continue
            out.add(dest)
            if anchor and dest.endswith(".md") and dest in info \
               and anchor not in info[dest][1]:
                problems.append("%s:%d: no heading for anchor: %s" % (rel(p), n, target))
    top = os.path.join(doc, "README.md")
    for p in info:
        base = os.path.basename(p)
        if base == "README.md":
            continue
        if MANUAL in p and base != "index.md":
            continue
        folder = os.path.join(os.path.dirname(p), "README.md")
        if folder in info and p not in linked[folder]:
            problems.append("%s:1: not linked from %s" % (rel(p), rel(folder)))
        if top in info and p not in linked[top]:
            problems.append("%s:1: not linked from README.md (the tree)" % rel(p))
    names = {}
    for p in info:
        if os.path.basename(p) != "README.md":
            names.setdefault(os.path.basename(p), []).append(rel(p))
    for name, where in sorted(names.items()):
        if len(where) > 1:
            problems.append("%s:1: file name also used by %s" % (where[0], ", ".join(where[1:])))
    return problems


def self_test():
    """A tree with one problem of each kind, and the things that must be ignored."""
    files = {
        "README.md": "# Doc\n- [A](a/README.md)\n- [one](a/one.md)\n- [dup](a/dup.md)\n"
                     "- [dup2](b/dup.md)\n",
        "a/README.md": "# A\n- [one](one.md)\n- [dup](dup.md)\n",
        "a/one.md": "# One\n## Same\n## Same\n"
                    "[ok](#same-1) [bad](#nothing) [gone](missing.md) [x](two.md#top)\n"
                    "`[inline](ignored.md)` [web](https://example.com/x.md)\n"
                    "```\n[block](ignored.md)\n```\n",
        "a/two.md": "# Top\n",
        "a/dup.md": "# D\n",
        "b/README.md": "# B\n- [dup](dup.md)\n",
        "b/dup.md": "# D\n",
    }
    with tempfile.TemporaryDirectory() as tmp:
        for name, text in files.items():
            os.makedirs(os.path.dirname(os.path.join(tmp, name)), exist_ok=True)
            with open(os.path.join(tmp, name), "w") as f:
                f.write(text)
        got = sorted(check(tmp))
    want = sorted([
        "a/one.md:4: no heading for anchor: #nothing",
        "a/one.md:4: no such file: missing.md",
        "a/two.md:1: not linked from README.md (the tree)",
        "a/two.md:1: not linked from a/README.md",
        "a/dup.md:1: file name also used by b/dup.md",
    ])
    if got == want:
        print("doc-links self-test: ok")
        return 0
    print("doc-links self-test: FAILED\n  got:  %s\n  want: %s"
          % ("\n        ".join(got), "\n        ".join(want)))
    return 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--doc", default=os.path.join(ROOT, "doc"))
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args()
    if a.self_test:
        return self_test()
    problems = check(a.doc)
    for p in problems:
        print("doc/" + p)
    if problems:
        print("doc-check: %d problem(s)" % len(problems))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
