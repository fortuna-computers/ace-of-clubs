// Host test for mail_draft.c: which old copy of a draft to delete, and reading a draft's header.
#include <stdio.h>
#include <string.h>

#include "mail_draft.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void test_stale(void)
{
    uint32_t out[8];
    // the UID of the copy saved before is known (UIDPLUS)
    CHECK(!draft_needs_search(12));
    CHECK(draft_stale(10, 12, NULL, 0, out, 8) == 1 && out[0] == 10);
    CHECK(draft_stale(0, 12, NULL, 0, out, 8) == 0);        // the first save
    CHECK(draft_stale(12, 12, NULL, 0, out, 8) == 0);       // never the new copy
    // no UIDPLUS: the search decides; the highest UID is the new copy
    CHECK(draft_needs_search(0));
    uint32_t one[] = { 31 };
    CHECK(draft_stale(0, 0, one, 1, out, 8) == 0);
    uint32_t two[] = { 31, 40 };
    CHECK(draft_stale(0, 0, two, 2, out, 8) == 1 && out[0] == 31);
    uint32_t three[] = { 40, 31, 35 };
    CHECK(draft_stale(0, 0, three, 3, out, 8) == 2 && out[0] == 31 && out[1] == 35);
    CHECK(draft_stale(0, 0, NULL, 0, out, 8) == 0);
    CHECK(draft_stale(0, 0, three, 3, out, 1) == 1);        // capped at max
}

static void test_read(void)
{
    const char *h = "Message-ID: <d1@ace>\r\nTo: \"Ann\" <ann@a.org>, bob@b.org\r\nCc: cy@c.org\r\n"
                    "Subject: =?utf-8?q?Caf=C3=A9?= plans\r\nIn-Reply-To: <o1@a.org>\r\nReferences: <o0@a.org> <o1@a.org>\r\n\r\n";
    draft_fields_t d;
    draft_read(h, strlen(h), &d);
    CHECK(strcmp(d.to, "\"Ann\" <ann@a.org>, bob@b.org") == 0);
    CHECK(strcmp(d.cc, "cy@c.org") == 0);
    CHECK(strcmp(d.subject, "Caf\xC3\xA9 plans") == 0);
    CHECK(strcmp(d.in_reply_to, "<o1@a.org>") == 0 && strcmp(d.references, "<o0@a.org> <o1@a.org>") == 0);
    CHECK(strcmp(d.message_id, "<d1@ace>") == 0);
    const char *bare = "Subject: x\r\n\r\n";
    draft_read(bare, strlen(bare), &d);
    CHECK(d.to[0] == '\0' && d.message_id[0] == '\0' && strcmp(d.subject, "x") == 0);
    char id[64];
    draft_new_id(3, 1700000000, id, sizeof id);
    CHECK(strcmp(id, "<draft.3.1700000000@ace>") == 0);
}

int main(void)
{
    test_stale();
    test_read();
    printf("test_mail_draft: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
