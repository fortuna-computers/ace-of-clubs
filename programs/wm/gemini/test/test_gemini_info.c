// Host tests for the Page Info text (programs/wm/gemini/gemini_info.c, task 17.19c2).
#include <stdio.h>
#include <string.h>

#include "gemini_info.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

int main(void)
{
    uint8_t fp[32];
    for (int i = 0; i < 32; i++)
        fp[i] = (uint8_t)(i * 8 + 1);
    char hex[80];
    gemini_fingerprint_hex(fp, hex, sizeof hex);
    CHECK(strcmp(hex, "0109 1119 2129 3139 4149 5159 6169 7179 8189 9199 a1a9 b1b9 c1c9 d1d9 e1e9 f1f9") == 0);
    gemini_fingerprint_hex(fp, hex, 12);   // short buffer: cut, never over
    CHECK(strlen(hex) < 12);

    gemini_pageinfo_t i = { .status = 20, .trust = GI_FIRST_SEEN };
    snprintf(i.meta, sizeof i.meta, "text/gemini");
    snprintf(i.version, sizeof i.version, "TLSv1.3");
    snprintf(i.cipher, sizeof i.cipher, "TLS-AES-128-GCM-SHA256");
    snprintf(i.subject, sizeof i.subject, "CN=example.org");
    memcpy(i.fingerprint, fp, 32);
    char text[512];
    size_t n = gemini_info_text(&i, "gemini://example.org/", text, sizeof text);
    CHECK(n == strlen(text));
    CHECK(strstr(text, "URL: gemini://example.org/\n") == text);
    CHECK(strstr(text, "Status: 20 text/gemini\n") != NULL);
    CHECK(strstr(text, "TLS: TLSv1.3, TLS-AES-128-GCM-SHA256\n") != NULL);
    CHECK(strstr(text, "Subject: CN=example.org\n") != NULL);
    CHECK(strstr(text, "\n0109 1119 2129 3139 4149 5159 6169 7179\n8189 9199 a1a9 b1b9 c1c9 d1d9 e1e9 f1f9\n") != NULL);
    CHECK(strstr(text, "Trust: first seen") != NULL);
    i.trust = GI_CHANGED_ACCEPTED;
    i.subject[0] = '\0';
    gemini_info_text(&i, "gemini://x/", text, sizeof text);
    CHECK(strstr(text, "Subject: (none)") != NULL && strstr(text, "Trust: changed, accepted") != NULL);
    i.trust = GI_REPLACED;
    gemini_info_text(&i, "gemini://x/", text, sizeof text);
    CHECK(strstr(text, "Trust: replaced an expired one") != NULL);
    i.trust = GI_KNOWN;
    gemini_info_text(&i, "gemini://x/", text, sizeof text);
    CHECK(strstr(text, "Trust: known") != NULL);
    i.trust = GI_CHANGED_REFUSED;
    gemini_info_text(&i, "gemini://x/", text, sizeof text);
    CHECK(strstr(text, "Trust: changed, not trusted") != NULL);
    char small[16];
    CHECK(gemini_info_text(&i, "gemini://x/", small, sizeof small) > sizeof small);   // snprintf's rule
    if (failures == 0)
        printf("test_gemini_info: ok\n");
    return failures != 0;
}
