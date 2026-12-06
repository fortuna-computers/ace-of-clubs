// Host unit tests for the config file format. Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config_parse.h"

#define CHECK_STR(actual, expected) do {                                     \
        const char *a_ = (actual), *e_ = (expected);                         \
        if (strcmp(a_, e_) != 0) {                                           \
            fprintf(stderr, "%s:%d: got \"%s\", expected \"%s\"\n",          \
                    __FILE__, __LINE__, a_, e_);                             \
            assert(0);                                                       \
        }                                                                    \
    } while (0)

// Everything config_parse reported, as text: "s.k=v;" per setting and
// "!line:why;" per bad line.
static char seen[1024];

static void on_entry(void *ctx, const char *section, const char *key,
                     const char *value)
{
    (void)ctx;
    size_t n = strlen(seen);
    snprintf(seen + n, sizeof seen - n, "%s.%s=%s;", section, key, value);
}

static void on_bad(void *ctx, int line, const char *why)
{
    (void)ctx;
    size_t n = strlen(seen);
    snprintf(seen + n, sizeof seen - n, "!%d:%s;", line, why);
}

static const char *parse(const char *text)
{
    seen[0] = '\0';
    config_parse(text, strlen(text), on_entry, on_bad, NULL);
    return seen;
}

static void test_parse_basic(void)
{
    CHECK_STR(parse(""), "");
    CHECK_STR(parse("[wifi]\nssid = Home\npassword=x\n"),
              "wifi.ssid=Home;wifi.password=x;");
    CHECK_STR(parse("[a]\nk = 1\n[b]\nk = 2"), "a.k=1;b.k=2;");   // no last '\n'
    CHECK_STR(parse("\r\n[a]\r\n  k  =  v w  \r\n"), "a.k=v w;");   // CRLF, spaces
    CHECK_STR(parse("[ a ]\nk =\n"), "a.k=;");                       // empty value
    CHECK_STR(parse("[a]\nk = 1\nk = 2\n"), "a.k=1;a.k=2;");         // both reported
}

static void test_parse_comments(void)
{
    CHECK_STR(parse("# top\n; also\n[a]\n  # indented\nk = v # not a comment\n"),
              "a.k=v # not a comment;");
    CHECK_STR(parse("[a]\npass = ;#=[x]\n"), "a.pass=;#=[x];");
}

static void test_parse_bad_lines(void)
{
    CHECK_STR(parse("k = v\n[a]\nk = v\n"), "!1:setting before any [section];a.k=v;");
    CHECK_STR(parse("[a\n[a.b]\n[]\n[a]\nnovalue\nbad key = 1\n= 2\nk = 3\n"),
              "!1:section header without ']';!2:bad section name;!3:bad section name;"
              "!5:no '=' (key = value);!6:bad key name;!7:bad key name;a.k=3;");

    char text[CONFIG_LINE_MAX + 64];
    strcpy(text, "[a]\nk = ");
    memset(text + 8, 'x', CONFIG_PARSE_VALUE_MAX + 1);
    strcpy(text + 8 + CONFIG_PARSE_VALUE_MAX + 1, "\nok = 1\n");
    CHECK_STR(parse(text), "!2:value too long;a.ok=1;");

    memset(text, ' ', CONFIG_LINE_MAX + 1);
    strcpy(text + CONFIG_LINE_MAX + 1, "\n");
    CHECK_STR(parse(text), "!1:line too long;");
}

static void test_names_values(void)
{
    assert(config_name_ok("wifi"));
    assert(config_name_ok("A-z_0"));
    assert(!config_name_ok(""));
    assert(!config_name_ok("a.b"));
    assert(!config_name_ok("a b"));
    assert(!config_name_ok("01234567890123456789012345678901"));   // 32
    assert(config_name_ok("0123456789012345678901234567890"));     // 31

    assert(config_value_ok(""));
    assert(config_value_ok("pa ss#;=[]"));
    assert(!config_value_ok(" lead"));
    assert(!config_value_ok("trail\t"));
    assert(!config_value_ok("two\nlines"));
    assert(!config_value_ok("cr\r"));
    char big[CONFIG_PARSE_VALUE_MAX + 2];
    memset(big, 'x', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    assert(!config_value_ok(big));
    big[CONFIG_PARSE_VALUE_MAX] = '\0';
    assert(config_value_ok(big));
}

static void test_list(void)
{
    config_list_t list = { 0 };
    for (int i = 0; i < 20; i++) {   // grows past its first size
        char key[8];
        snprintf(key, sizeof key, "k%d", i);
        assert(config_list_put(&list, "s", key, "rom", false));
    }
    assert(config_list_put(&list, "s", "k3", "sd", true));   // replaces in place
    assert(config_list_put(&list, "t", "k3", "sd", true));   // another section
    assert(list.count == 21);
    CHECK_STR(list.items[3].value, "sd");
    assert(list.items[3].from_sd);
    assert(!list.items[4].from_sd);
    CHECK_STR(list.items[20].section, "t");
    assert(config_list_find(&list, "t", "k3") == &list.items[20]);
    assert(config_list_find(&list, "t", "k4") == NULL);
    config_list_free(&list);
    assert(list.count == 0 && list.items == NULL);
}

static char edited[1024];

static const char *edit(const char *text, const char *section, const char *key,
                        const char *value)
{
    size_t len = strlen(text);
    size_t size = config_edit_size(len, section, key, value);
    assert(size < sizeof edited);
    memset(edited, '@', sizeof edited);
    size_t n = config_edit(text, len, section, key, value, edited);
    assert(n <= size);
    edited[n] = '\0';
    return edited;
}

static void test_edit_set(void)
{
    // A new file, a new section.
    CHECK_STR(edit("", "wifi", "ssid", "Home"), "[wifi]\nssid = Home\n");
    CHECK_STR(edit("# mine\n", "wifi", "ssid", "Home"),
              "# mine\n\n[wifi]\nssid = Home\n");
    // Replace in place, keeping comments, order and other sections.
    CHECK_STR(edit("# c\n[wifi]\nssid=Old  \npassword = p\n[time]\nzone = X\n",
                   "wifi", "ssid", "New value"),
              "# c\n[wifi]\nssid = New value\npassword = p\n[time]\nzone = X\n");
    // A longer value than the line it replaces.
    CHECK_STR(edit("[a]\nk=1\n", "a", "k", "a much longer value"),
              "[a]\nk = a much longer value\n");
    // A new key goes after the section's last setting, before blank lines.
    CHECK_STR(edit("[wifi]\nssid = H\n\n# time\n[time]\nzone = X\n", "wifi", "password", "p"),
              "[wifi]\nssid = H\npassword = p\n\n# time\n[time]\nzone = X\n");
    // An empty section: right after its header. No last '\n': one is added.
    CHECK_STR(edit("[a]\n[b]", "b", "k", "v"), "[a]\n[b]\nk = v\n");
    CHECK_STR(edit("[a]\nx = 1", "a", "k", "v"), "[a]\nx = 1\nk = v\n");
    // A section given twice: into the last one; a duplicate key: the first
    // line is replaced, later ones dropped.
    CHECK_STR(edit("[a]\nx = 1\n[b]\n[a]\ny = 2\n", "a", "k", "v"),
              "[a]\nx = 1\n[b]\n[a]\ny = 2\nk = v\n");
    CHECK_STR(edit("[a]\nk = 1\n[b]\nk = b\n[a]\nk = 2\n", "a", "k", "v"),
              "[a]\nk = v\n[b]\nk = b\n[a]\n");
    // Bad lines are kept as they were and are not settings; a key outside
    // any section isn't the key.
    CHECK_STR(edit("k = top\n[a\n[a]\nnovalue\n", "a", "k", "v"),
              "k = top\n[a\n[a]\nk = v\nnovalue\n");
    CHECK_STR(edit("[a]\r\nx = 1\r\n", "a", "k", "v"), "[a]\r\nx = 1\r\nk = v\n");
    // The same value again: the text comes back unchanged.
    CHECK_STR(edit("[a]\nk = v\n", "a", "k", "v"), "[a]\nk = v\n");
}

static void test_edit_unset(void)
{
    CHECK_STR(edit("", "a", "k", NULL), "");
    CHECK_STR(edit("[a]\nk = 1\nx = 2\n", "a", "k", NULL), "[a]\nx = 2\n");
    CHECK_STR(edit("[a]\nk = 1\n[a]\nk = 2\n", "a", "k", NULL), "[a]\n[a]\n");
    CHECK_STR(edit("[a]\nx = 1\n[b]\nk = 1\n", "a", "k", NULL), "[a]\nx = 1\n[b]\nk = 1\n");
}

int main(void)
{
    test_parse_basic();
    test_parse_comments();
    test_parse_bad_lines();
    test_names_values();
    test_list();
    test_edit_set();
    test_edit_unset();
    printf("test_config_parse: all passed\n");
    return 0;
}
