#!/usr/bin/env python3
"""Host tests for lua-manual.py (task 5.3): the conversion rules on small HTML
strings, and the generated pages in doc/developer/lua/manual/ when present.
Run by `make test`."""

import importlib.util
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("lua_manual", os.path.join(HERE, "lua-manual.py"))
lm = importlib.util.module_from_spec(spec)
spec.loader.exec_module(lm)

MANUAL_DIR = os.path.join(HERE, "..", "..", "doc", "developer", "lua", "manual")

TAIL = '<P CLASS="footer">Last update</P><!-- Last change: revised for Lua 5.5.1 -->'
CONTENTS = ('<H2><A NAME="index">Index</A></H2><TABLE><TR><TD>'
            '<H3><A NAME="functions">Lua functions</A></H3><P>'
            '<A HREF="manual.html#1">one</A><BR></TABLE>')
CONTENTS_REP = CONTENTS.replace("#1", "#pdf-string.rep")


def manual(body):
    """A manual.html with a title, the given body and the footer."""
    return ("<H1>Lua 5.5 Reference Manual</H1><p>by x" + body + TAIL)


def pages_of(body, contents=None):
    # By default the index links to the body's first anchor, so it resolves.
    contents = contents or CONTENTS.replace("#1", "#" + re.search(r'name="([^"]+)"', body).group(1))
    return lm.build(manual(body), contents)


def one(body, page="1-introduction.md"):
    return pages_of('<h1>1 &ndash; <a name="1">Introduction</a></h1>' + body)[page]


def body_of(text):
    """A page without its footer."""
    return text.split("\n---\n")[0]


STRING_REP = ('<h1>6 &ndash; <a name="6">The Standard Libraries</a></h1>'
              '<h2>6.5 &ndash; <a name="6.5">String Manipulation</a></h2><p>Text.'
              '<hr><h3><a name="pdf-string.rep"><code>string.rep (s, n [, sep])</code></a></h3>'
              '<p>Returns <code>n</code> copies.')


def check(cond, msg):
    if not cond:
        raise AssertionError(msg)


def test_headings():
    text = pages_of('<h1>1 &ndash; <a name="1">Introduction</a></h1><p>Hi.')["1-introduction.md"]
    check(text.startswith("# 1 \u2013 Introduction\n\nHi.\n"), text)
    p = pages_of(STRING_REP + '<h3>6.5.1 &ndash; <a name="6.5.1">Patterns</a></h3>')
    t = p["6.5-string.md"]
    check(t.startswith("# 6.5 \u2013 String Manipulation\n"), t)
    check("\n## string.rep (s, n \\[, sep\\])\n" in t, t)
    check("\n## 6.5.1 \u2013 Patterns\n" in t, t)
    check("# 6 \u2013 The Standard Libraries" in p["6-standard-libraries.md"], "chapter page")


def test_entry_anchor_in_index():
    p = pages_of(STRING_REP, CONTENTS_REP)
    check("(6.5-string.md#stringrep-s-n--sep)" in p["index.md"], p["index.md"])


def test_apii_line():
    t = one('<h3><a name="x">f</a></h3><span class="apii">[-0, +1, <em>m</em>]</span>'
            '<pre class="api">int f (void);</pre>')
    check("`[-0, +1, m]`" in t, t)


def test_pre_keeps_indentation():
    t = one("<p>Code:<pre>\nfor i = 1, 3 do\n    print(&lt;i&gt;)\nend\n</pre>")
    check("```lua\nfor i = 1, 3 do\n    print(<i>)\nend\n```" in t, t)


def test_pre_in_api_chapter_is_plain():
    body = ('<h1>4 &ndash; <a name="4">API</a></h1><pre>int x;</pre>')
    t = pages_of(body)["4-api.md"]
    check("```\nint x;\n```" in t, t)


def test_pre_drops_bold():
    t = one("<pre>if <b>then</b> x</pre>")
    check("if then x" in t and "**" not in t, t)


def test_inline():
    t = one("<p>A <code>x</code> and <b>bold</b> and <em>it</em> &ndash; &sect;3 &middot; "
            "a&nbsp;b and 2<sup>n</sup>.")
    check("A `x` and **bold** and *it* \u2013 \u00a73 \u00b7 a b and 2^n." in t, t)


def test_escaping():
    t = one("<p>a*b and [x] and a_b &lt;c&gt; &amp;amp; and 1. no")
    check("a\\*b and \\[x\\] and a\\_b \\<c\\> \\&amp; and 1. no" in t, t)
    t = one("<p>1. starts like a list")
    check("\n1\\. starts like a list" in t, t)
    t = one("<p>- starts like a bullet")
    check("\n\\- starts like a bullet" in t, t)


def test_code_with_backtick():
    t = one("<p><code>`</code> and <code>a`b</code>")
    check("`` ` `` and ``a`b``" in t, t)


def test_list():
    t = one("<ul><li>one<li>two<ul><li>deep</ul><li>three</ul><p>After.")
    check("- one\n- two\n  - deep\n- three\n\nAfter." in t, t)


def test_links():
    body = ('<h1>1 &ndash; <a name="1">Introduction</a></h1>'
            '<p>See <a href="#1.1">here</a>, <a href="#7">there</a> and '
            '<a href="https://example.org/x">web</a>.'
            '<h2>1.1 &ndash; <a name="1.1">Sub</a></h2>'
            '<h1>7 &ndash; <a name="7">Standalone</a></h1>')
    p = pages_of(body)
    check("[here](#11-\u2013-sub)" in p["1-introduction.md"], p["1-introduction.md"])
    check("[there](7-standalone.md#7-\u2013-standalone)" in p["1-introduction.md"], "cross page")
    check("[web](https://example.org/x)" in p["1-introduction.md"], "https")


def test_unknown_anchor():
    try:
        one('<p><a href="#nowhere">x</a>')
    except lm.ConvError as e:
        check("nowhere" in str(e), e)
        return
    raise AssertionError("an unknown anchor was accepted")


def test_unknown_tag():
    try:
        one("<p><blink>x</blink>")
    except lm.ConvError as e:
        check("blink" in str(e), e)
        return
    raise AssertionError("an unknown tag was accepted")


def test_duplicate_headings():
    t = one('<h2>1.1 &ndash; <a name="1.1">Same</a></h2><h3>Same</h3><h3>Same</h3><p>'
            '<a href="#1.1">a</a>')
    check("[a](#11-\u2013-same)" in t, t)
    slugs = lm.unique_slugs(["Same", "Same", "Same"])
    check(slugs == ["same", "same-1", "same-2"], slugs)


def test_slug_rule_of_ui_view():
    # view_markdown.c make_anchor(): lowercase ASCII, digits, - and _, spaces to -,
    # non-ASCII kept, the rest dropped.
    cases = {
        "6.5 \u2013 String Manipulation": "65-\u2013-string-manipulation",
        "string.format (formatstring, \u00b7\u00b7\u00b7)": "stringformat-formatstring-\u00b7\u00b7\u00b7",
        "lua_absindex": "lua_absindex",
        "\u00a73 [x] (y)": "\u00a73-x-y",
    }
    for text, want in cases.items():
        check(lm.slug(text) == want, "%r -> %r, want %r" % (text, lm.slug(text), want))


def test_heading_levels_are_relative_to_the_page():
    t = pages_of(STRING_REP + '<h4>Sub <b>x</b></h4>')["6.5-string.md"]
    check("\n### Sub x\n" in t, t)


def test_footer_on_every_page():
    for name, text in pages_of(STRING_REP, None).items():
        check(text.rstrip().endswith("edit the script, not this page.*"), name)


def test_index_redirect_and_missing():
    body = '<h1>6 &ndash; <a name="6">L</a></h1><h2>6.1 &ndash; <a name="6.1">Load</a></h2>'
    c = CONTENTS.replace("#1", "#pdf-LUA_COLIBNAME")
    check("6-standard-libraries.md#" in pages_of(body, c)["index.md"], "redirect")
    try:
        pages_of(body, CONTENTS_REP)
    except lm.ConvError as e:
        check("pdf-string.rep" in str(e), e)
        return
    raise AssertionError("a missing index anchor was accepted")


def test_long_file_name():
    old = dict(lm.PAGES)
    lm.PAGES["1"] = "x" * 40
    try:
        one("<p>x")
    except lm.ConvError as e:
        check("over" in str(e), e)
    else:
        raise AssertionError("a long file name was accepted")
    finally:
        lm.PAGES.clear()
        lm.PAGES.update(old)


def test_generated_folder():
    if not os.path.isdir(MANUAL_DIR):
        print("skip: no generated folder")
        return
    files = [f for f in os.listdir(MANUAL_DIR) if f.endswith(".md")]
    check(files, "no pages")
    slugs = {}
    for f in files:
        check(len(f) <= lm.MAX_NAME, "file name over the limit: " + f)
        lines = open(os.path.join(MANUAL_DIR, f), encoding="utf-8").read().split("\n")
        heads, fenced = [], False
        for n, line in enumerate(lines, 1):
            if line.startswith("```"):
                fenced = not fenced
                continue
            if fenced:
                continue
            bare = re.sub(r"(`+).*?\1", "", line).replace("\\<", "")   # outside code spans
            check(not re.search(r"<[a-zA-Z/]", bare), "%s:%d: HTML: %s" % (f, n, line))
            m = re.match(r"#+ (.*)", line)
            if m:
                heads.append(re.sub(r"\\(.)", r"\1", m.group(1)))
        slugs[f] = set(lm.unique_slugs(heads))
    link = re.compile(r"\]\(([^)#]*)#([^)]*)\)")
    for f in files:
        text = open(os.path.join(MANUAL_DIR, f), encoding="utf-8").read()
        for page, anchor in link.findall(text):
            if page.startswith("https:"):
                continue
            target = page or f
            check(target in slugs, "%s links to a missing page %s" % (f, target))
            check(anchor in slugs[target], "%s: no heading #%s in %s" % (f, anchor, target))


def main():
    tests = [(n, f) for n, f in sorted(globals().items()) if n.startswith("test_")]
    for name, fn in tests:
        fn()
    print("test_lua_manual: %d tests passed" % len(tests))


if __name__ == "__main__":
    sys.exit(main())
