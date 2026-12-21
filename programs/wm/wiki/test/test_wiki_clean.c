// Host test of wiki_clean: each dropped class, nesting, sections, math, URLs, odd input.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wiki_clean.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// Clean in and compare with want.
static void eq(int line, const char *lang, const char *in, const char *want)
{
    size_t n;
    char *out = wiki_clean(in, strlen(in), lang, &n);
    if (out == NULL || strcmp(out, want) != 0 || n != strlen(want)) {
        printf("FAIL line %d:\n  in:   %s\n  want: %s\n  got:  %s\n", line, in, want, out != NULL ? out : "(null)");
        fails++;
    }
    free(out);
}
#define EQ(in, want) eq(__LINE__, "en", in, want)
#define EQPT(in, want) eq(__LINE__, "pt", in, want)

int main(void)
{
    EQ("", "");
    EQ("<p>Hello <b>world</b></p>", "<p>Hello <b>world</b></p>");

    // Each dropped element, once.
    EQ("<p>a</p><style>p{x:<y}</style><p>b</p>", "<p>a</p><p>b</p>");
    EQ("<p>a<script>if (a<b) {}</script>b</p>", "<p>ab</p>");
    EQ("<p>a<link rel=\"x\" href=\"y\">b</p>", "<p>ab</p>");
    EQ("<h3>T<span class=\"mw-editsection\">[<a>edit</a>]</span></h3>", "<h3>T</h3>");
    EQ("<p>x<sup class=\"reference\" id=\"c1\"><a>[1]</a></sup>.</p>", "<p>x.</p>");
    EQ("<p>x<sup class=\"other\">2</sup></p>", "<p>x<sup class=\"other\">2</sup></p>");
    EQ("<div class=\"reflist\">r</div>k", "k");
    EQ("<ol class=\"references\"><li>r</li></ol>k", "k");
    EQ("<div class=\"mw-references-wrap mw-references-columns\">r</div>k", "k");
    EQ("<div class=\"navbox\">n</div>k", "k");
    EQ("<table class=\"vertical-navbox nowraplinks\"><tr><td>n</td></tr></table>k", "k");
    EQ("<div class=\"navbox-styles\">n</div>k", "k");
    EQ("<div class=\"metadata plainlinks\">n</div>k", "k");
    EQ("<div class=\"box-x ambox ambox-style\">n</div>k", "k");
    EQ("<span class=\"noprint\">n</span>k", "k");
    EQ("<p class=\"mw-empty-elt\"></p>k", "k");
    EQ("<div class=\"sistersitebox\">n</div>k", "k");
    EQ("<div class=\"navbox-extra\">stay</div>", "<div class=\"navbox-extra\">stay</div>");   // whole class names

    // Nested divs inside a navbox go with it; the text after stays.
    EQ("<p>a</p><div class=\"navbox\"><div><div>x</div></div><div>y</div></div><p>b</p>", "<p>a</p><p>b</p>");
    // Unbalanced input: an element that never closes is kept.
    EQ("<p>a</p><div class=\"navbox\"><div>x</div><p>rest</p>",
       "<p>a</p><div class=\"navbox\"><div>x</div><p>rest</p>");
    EQ("<p>1 < 2 and <b>x</b></p>", "<p>1 < 2 and <b>x</b></p>");
    EQ("<p>a</p><div class=\"navbox\"", "<p>a</p><div class=\"navbox\"");
    EQ("<!-- <div class=\"navbox\"> --><p>a</p>", "<!-- <div class=\"navbox\"> --><p>a</p>");

    // Sections: new skin wrapper, up to the next level-2 heading, h3 inside dropped with it.
    EQ("<p>t</p><div class=\"mw-heading mw-heading2\"><h2 id=\"References\">References</h2></div>"
       "<p>r</p><div class=\"mw-heading mw-heading3\"><h3>Sub</h3></div><p>s</p>"
       "<div class=\"mw-heading mw-heading2\"><h2 id=\"More\">More</h2></div><p>m</p>",
       "<p>t</p><div class=\"mw-heading mw-heading2\"><h2 id=\"More\">More</h2></div><p>m</p>");
    // Old skin: a bare h2 with a span.
    EQ("<h2><span class=\"mw-headline\">External links</span></h2><ul><li>x</li></ul><h2>Next</h2><p>n</p>",
       "<h2>Next</h2><p>n</p>");
    // A section that is not in the list stays; so does one at the end that is not.
    EQ("<h2>History</h2><p>h</p>", "<h2>History</h2><p>h</p>");
    // The last section runs to the end of the input.
    EQ("<p>a</p><h2>Notes</h2><p>n</p>", "<p>a</p>");
    // Every English name.
    static const char *const en[] = { "References", "Notes", "External links", "Further reading", "Bibliography",
                                      "Sources", "Citations" };
    for (size_t i = 0; i < sizeof en / sizeof en[0]; i++) {
        char in[200];
        snprintf(in, sizeof in, "<h2>%s</h2><p>x</p><h2>Keep</h2>", en[i]);
        EQ(in, "<h2>Keep</h2>");
    }
    // Portuguese names go in a pt article only.
    EQPT("<h2>Referências</h2><p>x</p><h2>Ligações externas</h2><p>y</p><h2>Manter</h2>", "<h2>Manter</h2>");
    EQPT("<h2>Notas</h2><p>x</p><h2>Bibliografia</h2><p>y</p><h2>Fontes</h2><h2>Leitura adicional</h2><h2>K</h2>",
         "<h2>K</h2>");
    EQ("<h2>Referências</h2><p>x</p>", "<h2>Referências</h2><p>x</p>");
    EQPT("<h2>References</h2><p>x</p>", "<h2>References</h2><p>x</p>");
    // A section inside an element stops at its end.
    EQ("<div><h2>Notes</h2><p>n</p></div><p>after</p>", "<div></div><p>after</p>");

    // Math: the fallback image's alt stands for the element.
    EQ("<p>x <span class=\"mwe-math-element\"><span class=\"mwe-math-mathml-inline\" style=\"display:none\">"
       "<math>m</math></span><img src=\"//x/y.svg\" alt=\"{\\displaystyle a^{2}}\"></span> y</p>",
       "<p>x {\\displaystyle a^{2}} y</p>");
    EQ("<span class=\"mwe-math-element\"><b>no image</b></span>",
       "<span class=\"mwe-math-element\"><b>no image</b></span>");

    // Protocol-relative URLs.
    EQ("<img src=\"//upload.wikimedia.org/a.png\" srcset=\"//u/a.png 1.5x, //u/b.png 2x\" alt=\"//x\">",
       "<img src=\"https://upload.wikimedia.org/a.png\" alt=\"//x\">");
    // srcset: the widest candidate that fits WIKI_IMG_MAX_W, from the 1x width; srcset is dropped.
    EQ("<img src=\"//u/a.png\">", "<img src=\"https://u/a.png\">");                       // 1x only
    EQ("<img src=\"//u/a.png\" width=\"220\" srcset=\"//u/b.png 1.5x, //u/c.png 2x\" alt=\"a b\">",
       "<img src=\"https://u/c.png\" width=\"220\" alt=\"a b\">");                          // 2x = 440 fits
    EQ("<img src=\"/a.png\" width=\"300\" srcset=\"/b.png 1.5x, /c.png 2x\">",
       "<img src=\"/c.png\" width=\"300\">");                                              // 2x = 600 fits
    EQ("<img src=\"/a.png\" width=\"400\" srcset=\"/b.png 1.5x, /c.png 2x\">",
       "<img src=\"/b.png\" width=\"400\">");                                              // 1.5x = 600 fits
    EQ("<img src=\"/a.png\" width=\"500\" srcset=\"/b.png 1.5x, /c.png 2x\">",
       "<img src=\"/a.png\" width=\"500\">");                                              // none fits: src
    EQ("<img src=\"/a.png\" srcset=\"/b.png 1.5x\">", "<img src=\"/a.png\">");           // no width: src
    EQ("<img src=\"/a.png\" width=\"100\" srcset=\"/b,1.png 2x\">", "<img src=\"/b,1.png\" width=\"100\">");
    EQ("<img src=\"/a.png\" width=\"100\" srcset=\"/b.png 300w, /c.png 700w\"/>", "<img src=\"/b.png\" width=\"100\"/>");
    EQ("<a href='//en.wikipedia.org/x'>l</a><a href=\"/wiki/A\">m</a><a href=\"https://x/\">n</a>",
       "<a href='https://en.wikipedia.org/x'>l</a><a href=\"/wiki/A\">m</a><a href=\"https://x/\">n</a>");

    // The output is smaller than the input for a big input, and the length is right.
    char *big = malloc(300000);
    size_t n = 0;
    for (int i = 0; i < 2000; i++)
        n += (size_t)sprintf(big + n, "<p>para %d</p><div class=\"navbox\"><div>x</div></div><sup class=\"reference\">[%d]</sup>", i, i);
    size_t outn;
    char *out = wiki_clean(big, n, "en", &outn);
    CHECK(out != NULL && outn == strlen(out) && outn < n / 2);
    free(out);
    free(big);

    if (fails == 0)
        printf("test_wiki_clean: ok\n");
    return fails != 0;
}
