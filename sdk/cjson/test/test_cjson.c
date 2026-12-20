// Host test for the vendored cJSON (17.15a): our use of it, not cJSON's own suite.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static size_t cur_bytes, peak_bytes;

// Each block carries its size in front, so the hooks can count live bytes.
static void *count_malloc(size_t n)
{
    size_t *p = malloc(n + sizeof(size_t) * 2);
    if (!p)
        return NULL;
    *p = n;
    cur_bytes += n;
    if (cur_bytes > peak_bytes)
        peak_bytes = cur_bytes;
    return (char *)p + sizeof(size_t) * 2;
}

static void count_free(void *q)
{
    if (!q)
        return;
    size_t *p = (size_t *)((char *)q - sizeof(size_t) * 2);
    cur_bytes -= *p;
    free(p);
}

static void test_object(void)
{
    const char *js = "{\"query\":{\"pages\":[{\"title\":\"Ace\",\"links\":[{\"t\":\"a\"},{\"t\":\"b\"}]}]},\"n\":42,\"ok\":true}";
    cJSON *root = cJSON_Parse(js);
    CHECK(root != NULL);
    cJSON *pages = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(root, "query"), "pages");
    CHECK(cJSON_IsArray(pages) && cJSON_GetArraySize(pages) == 1);
    cJSON *page = cJSON_GetArrayItem(pages, 0);
    cJSON *title = cJSON_GetObjectItemCaseSensitive(page, "title");
    CHECK(cJSON_IsString(title) && strcmp(title->valuestring, "Ace") == 0);
    cJSON *links = cJSON_GetObjectItemCaseSensitive(page, "links");
    CHECK(cJSON_GetArraySize(links) == 2);
    cJSON *l1 = cJSON_GetArrayItem(links, 1);
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(l1, "t")->valuestring, "b") == 0);
    CHECK(cJSON_GetObjectItemCaseSensitive(root, "n")->valueint == 42);
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "ok")));
    CHECK(cJSON_GetObjectItemCaseSensitive(root, "N") == NULL);   // case sensitive
    CHECK(cJSON_GetObjectItemCaseSensitive(root, "absent") == NULL);
    cJSON_Delete(root);
}

static void test_strings(void)
{
    cJSON *r = cJSON_Parse("{\"s\":\"a\\\"b\\nc\\u00e9 \\ud83d\\ude00\"}");
    CHECK(r != NULL);
    const char *s = cJSON_GetObjectItemCaseSensitive(r, "s")->valuestring;
    CHECK(strcmp(s, "a\"b\nc\xc3\xa9 \xf0\x9f\x98\x80") == 0);
    cJSON_Delete(r);
}

static void test_malformed(void)
{
    const char *bad = "{\"a\":}";
    CHECK(cJSON_Parse(bad) == NULL);
    const char *e = cJSON_GetErrorPtr();
    CHECK(e != NULL && e >= bad && e <= bad + strlen(bad));

    const char *trunc = "{\"a\":[1,2";
    CHECK(cJSON_Parse(trunc) == NULL);
    e = cJSON_GetErrorPtr();
    CHECK(e != NULL && e >= trunc && e <= trunc + strlen(trunc));
}

static void test_no_nul(void)
{
    // A buffer that is not NUL-terminated: the byte after the length is garbage.
    char buf[8];
    memcpy(buf, "{\"a\":1}", 7);
    buf[7] = 'X';
    cJSON *r = cJSON_ParseWithLength(buf, 7);
    CHECK(r != NULL && cJSON_GetObjectItemCaseSensitive(r, "a")->valueint == 1);
    cJSON_Delete(r);
}

static void test_big_string(void)
{
    size_t n = 1024 * 1024;
    char *js = malloc(n + 16);
    memcpy(js, "{\"x\":\"", 6);
    memset(js + 6, 'a', n);
    memcpy(js + 6 + n, "\"}", 3);

    cJSON_Hooks h = { count_malloc, count_free };
    cJSON_InitHooks(&h);
    cur_bytes = peak_bytes = 0;
    cJSON *r = cJSON_Parse(js);
    CHECK(r != NULL);
    cJSON *x = cJSON_GetObjectItemCaseSensitive(r, "x");
    CHECK(cJSON_IsString(x) && strlen(x->valuestring) == n);
    printf("1 MB string: peak %zu bytes of malloc (input %zu)\n", peak_bytes, n + 8);
    cJSON_Delete(r);
    CHECK(cur_bytes == 0);
    cJSON_InitHooks(NULL);
    free(js);
}

int main(void)
{
    test_object();
    test_strings();
    test_malformed();
    test_no_nul();
    test_big_string();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
