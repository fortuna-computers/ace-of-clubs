// Host test for imap_parse.c: Gmail-style transcripts and bad input.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "imap_parse.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int parse(const char *s, imap_resp_t *r)
{
    char err[80];
    int rc = imap_parse(s, strlen(s), r, err, sizeof err);
    if (rc < 0)
        printf("  parse error: %s\n  in: %.100s\n", err, s);
    return rc;
}

static int bad(const char *s)
{
    imap_resp_t r;
    char err[80] = "";
    int rc = imap_parse(s, strlen(s), &r, err, sizeof err);
    if (rc == 0) {
        printf("  accepted: %.80s\n", s);
        imap_resp_free(&r);
        return 0;
    }
    return err[0] != '\0';
}

static void test_status(void)
{
    imap_resp_t r;
    CHECK(parse("A12 OK [READ-WRITE] SELECT completed\r\n", &r) == 0);
    CHECK(r.kind == IMAP_TAGGED && strcmp(r.tag, "A12") == 0 && r.status == IMAP_OK);
    CHECK(strcmp(r.code, "READ-WRITE") == 0 && !r.has_code_num && strcmp(r.text, "SELECT completed") == 0);
    imap_resp_free(&r);

    CHECK(parse("A3 NO [AUTHENTICATIONFAILED] Invalid credentials (Failure)\r\n", &r) == 0);
    CHECK(r.status == IMAP_NO && strcmp(r.code, "AUTHENTICATIONFAILED") == 0);
    CHECK(strcmp(r.text, "Invalid credentials (Failure)") == 0);
    imap_resp_free(&r);

    CHECK(parse("A4 bad Unknown command\r\n", &r) == 0 && r.status == IMAP_BAD);
    imap_resp_free(&r);

    CHECK(parse("* OK [UIDVALIDITY 3857529045] UIDs valid\r\n", &r) == 0);
    CHECK(r.kind == IMAP_UNTAGGED && r.status == IMAP_OK && r.data == IMAP_D_NONE);
    CHECK(strcmp(r.code, "UIDVALIDITY") == 0 && r.has_code_num && r.code_num == 3857529045u);
    imap_resp_free(&r);

    CHECK(parse("* OK [uidnext 4392] Predicted next UID\r\n", &r) == 0);
    CHECK(strcmp(r.code, "UIDNEXT") == 0 && r.code_num == 4392);
    imap_resp_free(&r);

    CHECK(parse("* OK [CAPABILITY IMAP4rev1 UNSELECT IDLE] Gimap ready\r\n", &r) == 0);
    CHECK(r.caps != NULL && imap_has_cap(r.caps, "idle") && !imap_has_cap(r.caps, "MOVE"));
    imap_resp_free(&r);

    CHECK(parse("* BYE LOGOUT Requested\r\n", &r) == 0 && r.status == IMAP_BYE && strcmp(r.text, "LOGOUT Requested") == 0);
    imap_resp_free(&r);

    CHECK(parse("+ idling\r\n", &r) == 0 && r.kind == IMAP_CONTINUE && strcmp(r.text, "idling") == 0);
    imap_resp_free(&r);
    CHECK(parse("+\r\n", &r) == 0 && r.kind == IMAP_CONTINUE && r.text[0] == '\0');
    imap_resp_free(&r);
}

static void test_data(void)
{
    imap_resp_t r;
    CHECK(parse("* 172 EXISTS\r\n", &r) == 0 && r.data == IMAP_D_EXISTS && r.num == 172);
    imap_resp_free(&r);
    CHECK(parse("* 1 RECENT\r\n", &r) == 0 && r.data == IMAP_D_RECENT && r.num == 1);
    imap_resp_free(&r);
    CHECK(parse("* 44 EXPUNGE\r\n", &r) == 0 && r.data == IMAP_D_EXPUNGE && r.num == 44);
    imap_resp_free(&r);

    CHECK(parse("* CAPABILITY IMAP4rev1 UNSELECT IDLE NAMESPACE QUOTA ID XLIST CHILDREN X-GM-EXT-1 UIDPLUS COMPRESS=DEFLATE ENABLE MOVE CONDSTORE ESEARCH UTF8=ACCEPT\r\n", &r) == 0);
    CHECK(r.data == IMAP_D_CAPABILITY && imap_has_cap(r.caps, "MOVE") && imap_has_cap(r.caps, "x-gm-ext-1"));
    CHECK(!imap_has_cap(r.caps, "STARTTLS") && !imap_has_cap(r.caps, "MOV"));
    imap_resp_free(&r);

    CHECK(parse("* FLAGS (\\Answered \\Flagged \\Draft \\Deleted \\Seen $Phishing NonJunk)\r\n", &r) == 0);
    CHECK(r.data == IMAP_D_FLAGS && r.flags == (IMAP_F_ANSWERED | IMAP_F_FLAGGED | IMAP_F_DRAFT | IMAP_F_DELETED | IMAP_F_SEEN));
    imap_resp_free(&r);

    CHECK(parse("* SEARCH 4 9 10 4000000000\r\n", &r) == 0 && r.data == IMAP_D_SEARCH && r.nuids == 4);
    CHECK(r.uids[0] == 4 && r.uids[3] == 4000000000u);
    imap_resp_free(&r);
    CHECK(parse("* SEARCH\r\n", &r) == 0 && r.data == IMAP_D_SEARCH && r.nuids == 0 && r.uids == NULL);
    imap_resp_free(&r);
    {   // many numbers: the array grows
        char big[4000] = "* SEARCH";
        for (int i = 1; i <= 300; i++)
            sprintf(big + strlen(big), " %d", i);
        strcat(big, "\r\n");
        CHECK(parse(big, &r) == 0 && r.nuids == 300 && r.uids[299] == 300);
        imap_resp_free(&r);
    }

    CHECK(parse("* STATUS INBOX (MESSAGES 3)\r\n", &r) == 0 && r.data == IMAP_D_OTHER);
    imap_resp_free(&r);
}

static void test_list(void)
{
    imap_resp_t r;
    CHECK(parse("* LIST (\\HasNoChildren) \"/\" \"INBOX\"\r\n", &r) == 0 && r.data == IMAP_D_LIST);
    CHECK(r.folder.attrs == IMAP_L_HASNOCHILDREN && r.folder.delim == '/' && strcmp(r.folder.raw, "INBOX") == 0);
    imap_resp_free(&r);

    CHECK(parse("* LIST (\\HasNoChildren \\Trash) \"/\" \"[Gmail]/Trash\"\r\n", &r) == 0);
    CHECK(r.folder.attrs == (IMAP_L_HASNOCHILDREN | IMAP_L_TRASH) && strcmp(r.folder.name, "[Gmail]/Trash") == 0);
    imap_resp_free(&r);

    CHECK(parse("* LIST (\\Noselect \\HasChildren) \"/\" \"[Gmail]\"\r\n", &r) == 0);
    CHECK(r.folder.attrs == (IMAP_L_NOSELECT | IMAP_L_HASCHILDREN));
    imap_resp_free(&r);

    CHECK(parse("* LIST (\\HasNoChildren) \"/\" \"Entw&APw-rfe\"\r\n", &r) == 0);
    CHECK(strcmp(r.folder.raw, "Entw&APw-rfe") == 0 && strcmp(r.folder.name, "Entw\xC3\xBCrfe") == 0);
    imap_resp_free(&r);

    CHECK(parse("* LIST (\\All \\HasNoChildren) \"/\" \"[Gmail]/All Mail\"\r\n", &r) == 0);
    CHECK(r.folder.attrs == (IMAP_L_ALL | IMAP_L_HASNOCHILDREN) && strcmp(r.folder.name, "[Gmail]/All Mail") == 0);
    imap_resp_free(&r);

    // Gmail's special-use folders (RFC 6154 attributes): Drafts, Sent, Trash, All, Archive.
    CHECK(parse("* LIST (\\HasNoChildren \\Drafts) \"/\" \"[Gmail]/Drafts\"\r\n", &r) == 0);
    CHECK(r.folder.attrs == (IMAP_L_HASNOCHILDREN | IMAP_L_DRAFTS) && strcmp(r.folder.name, "[Gmail]/Drafts") == 0);
    imap_resp_free(&r);
    CHECK(parse("* LIST (\\HasNoChildren \\Sent) \"/\" \"[Gmail]/Sent Mail\"\r\n", &r) == 0);
    CHECK((r.folder.attrs & IMAP_L_SENT) != 0);
    imap_resp_free(&r);
    CHECK(parse("* LIST (\\HasNoChildren \\Archive) \"/\" \"Archive\"\r\n", &r) == 0);
    CHECK((r.folder.attrs & IMAP_L_ARCHIVE) != 0);
    imap_resp_free(&r);

    // The response code of a tagged OK: APPENDUID keeps both numbers.
    CHECK(parse("A5 OK [APPENDUID 38505 3955] APPEND completed\r\n", &r) == 0 && r.kind == IMAP_TAGGED);
    CHECK(strcmp(r.code, "APPENDUID") == 0 && r.has_code_num && r.code_num == 38505
          && r.has_code_num2 && r.code_num2 == 3955 && strcmp(r.text, "APPEND completed") == 0);
    imap_resp_free(&r);
    CHECK(parse("A6 OK [UIDNEXT 12] ok\r\n", &r) == 0 && r.has_code_num && !r.has_code_num2);
    imap_resp_free(&r);

    CHECK(parse("* LIST () NIL Inbox\r\n", &r) == 0 && r.folder.delim == 0 && strcmp(r.folder.name, "Inbox") == 0);
    imap_resp_free(&r);

    // Name as a literal, and a name that is not valid modified UTF-7.
    CHECK(parse("* LIST () \".\" {5}\r\nA B&C\r\n", &r) == 0 && strcmp(r.folder.raw, "A B&C") == 0 && strcmp(r.folder.name, "A B&C") == 0);
    imap_resp_free(&r);
}

static void test_utf7(void)
{
    char o[64];
    CHECK(imap_utf7_decode("INBOX", o, sizeof o) == 5 && strcmp(o, "INBOX") == 0);
    CHECK(imap_utf7_decode("A &- B", o, sizeof o) == 5 && strcmp(o, "A & B") == 0);
    CHECK(imap_utf7_decode("Entw&APw-rfe", o, sizeof o) == 9 && strcmp(o, "Entw\xC3\xBCrfe") == 0);
    CHECK(imap_utf7_decode("&ZeVnLIqe-", o, sizeof o) == 9 && strcmp(o, "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E") == 0);   // Japanese
    CHECK(imap_utf7_decode("&2D3eAA-", o, sizeof o) == 4 && (unsigned char)o[0] == 0xF0 && (unsigned char)o[1] == 0x9F);
    CHECK(imap_utf7_decode("&AOkA6Q-", o, sizeof o) == 4 && strcmp(o, "\xC3\xA9\xC3\xA9") == 0);   // two chars in one run
    CHECK(imap_utf7_decode("&Zeb", o, sizeof o) == -1);                     // not closed
    CHECK(imap_utf7_decode("&-", o, sizeof o) == 1);
    CHECK(imap_utf7_decode("&A-", o, sizeof o) == -1);                      // half a unit
    CHECK(imap_utf7_decode("&2D0-", o, sizeof o) == -1);                    // lone high surrogate
    CHECK(imap_utf7_decode("caf\xC3\xA9", o, sizeof o) == -1);              // raw 8-bit
    CHECK(imap_utf7_decode("abcdef", o, 4) == 3 && strcmp(o, "abc") == 0);  // cut
}

static void test_fetch_flags(void)
{
    imap_resp_t r;
    CHECK(parse("* 12 FETCH (UID 4392 FLAGS (\\Seen \\Answered) INTERNALDATE \"17-Jul-1996 02:44:25 -0700\" RFC822.SIZE 4286)\r\n", &r) == 0);
    CHECK(r.data == IMAP_D_FETCH && r.fetch.seq == 12 && r.fetch.uid == 4392 && r.fetch.has_flags);
    CHECK(r.fetch.flags == (IMAP_F_SEEN | IMAP_F_ANSWERED) && r.fetch.size == 4286);
    CHECK(strcmp(r.fetch.internaldate, "17-Jul-1996 02:44:25 -0700") == 0 && !r.fetch.has_envelope && r.fetch.body == NULL);
    imap_resp_free(&r);

    // Gmail adds items we do not use; they are skipped, even lists.
    CHECK(parse("* 3 FETCH (X-GM-MSGID 1278455344230334865 X-GM-LABELS (\\Inbox \"My label\") UID 77 FLAGS ())\r\n", &r) == 0);
    CHECK(r.fetch.uid == 77 && r.fetch.has_flags && r.fetch.flags == 0);
    imap_resp_free(&r);

    // A flag update only.
    CHECK(parse("* 5 FETCH (FLAGS (\\Seen))\r\n", &r) == 0 && r.fetch.uid == 0 && r.fetch.flags == IMAP_F_SEEN);
    imap_resp_free(&r);
}

static void test_envelope(void)
{
    imap_resp_t r;
    // Encoded subject, NIL fields (no cc, bcc, in-reply-to), a name with an encoded word, two to's.
    const char *s =
        "* 7 FETCH (UID 100 ENVELOPE (\"Mon, 7 Feb 1994 21:52:25 -0800\" "
        "\"=?UTF-8?B?Q2Fmw6kgbWVudQ==?= \\\"today\\\"\" "
        "((\"=?ISO-8859-1?Q?Andr=E9?= Wagner\" NIL \"andre\" \"example.com\")) "
        "((NIL NIL \"sender\" \"example.com\")) "
        "((\"Reply Box\" NIL \"reply\" \"example.org\")) "
        "((\"Bob\" NIL \"bob\" \"b.example\")(NIL NIL \"carol\" \"c.example\")) "
        "NIL NIL NIL \"<1234@example.com>\"))\r\n";
    CHECK(parse(s, &r) == 0 && r.fetch.has_envelope && r.fetch.uid == 100);
    imap_envelope_t *e = &r.fetch.env;
    CHECK(strcmp(e->date, "Mon, 7 Feb 1994 21:52:25 -0800") == 0);
    CHECK(strcmp(e->subject, "Caf\xC3\xA9 menu \"today\"") == 0);
    CHECK(e->from.n == 1 && strcmp(e->from.v[0].name, "Andr\xC3\xA9 Wagner") == 0 && strcmp(e->from.v[0].addr, "andre@example.com") == 0);
    CHECK(e->reply_to.n == 1 && strcmp(e->reply_to.v[0].addr, "reply@example.org") == 0);
    CHECK(e->to.n == 2 && e->to.v[1].name[0] == '\0' && strcmp(e->to.v[1].addr, "carol@c.example") == 0);
    CHECK(e->cc.n == 0 && e->cc.v == NULL && e->in_reply_to[0] == '\0' && strcmp(e->message_id, "<1234@example.com>") == 0);
    imap_resp_free(&r);

    // Literals inside the envelope (subject and a name), and a group in the to list.
    s = "* 8 FETCH (ENVELOPE (\"Tue, 8 Feb 1994 10:00:00 +0000\" {12}\r\nHello\r\nthere "
        "((" "{3}\r\nA\"B NIL \"x\" \"y.z\")) NIL NIL "
        "((NIL NIL \"Group\" NIL)(NIL NIL \"m\" \"n.o\")(NIL NIL NIL NIL)) NIL NIL \"<r@x>\" \"<m@x>\"))\r\n";
    CHECK(parse(s, &r) == 0);
    e = &r.fetch.env;
    CHECK(strcmp(e->subject, "Hello\r\nthere") == 0);
    CHECK(e->from.n == 1 && strcmp(e->from.v[0].name, "A\"B") == 0);
    CHECK(e->to.n == 1 && strcmp(e->to.v[0].addr, "m@n.o") == 0);
    CHECK(strcmp(e->in_reply_to, "<r@x>") == 0 && strcmp(e->message_id, "<m@x>") == 0);
    imap_resp_free(&r);

    // A bad base64 word stays as it was.
    s = "* 9 FETCH (ENVELOPE (NIL \"=?UTF-8?B?!!!?=\" NIL NIL NIL NIL NIL NIL NIL NIL))\r\n";
    CHECK(parse(s, &r) == 0 && strcmp(r.fetch.env.subject, "=?UTF-8?B?!!!?=") == 0);
    imap_resp_free(&r);

    // A very long subject is cut, not an error.
    {
        char big[3000];
        strcpy(big, "* 1 FETCH (ENVELOPE (NIL \"");
        for (int i = 0; i < 1500; i++)
            strcat(big, "x");
        strcat(big, "\" NIL NIL NIL NIL NIL NIL NIL NIL))\r\n");
        CHECK(parse(big, &r) == 0 && strlen(r.fetch.env.subject) == 255);
        imap_resp_free(&r);
    }
}

static void test_bodystructure(void)
{
    imap_resp_t r;
    // Single part text/plain.
    CHECK(parse("* 1 FETCH (UID 5 BODYSTRUCTURE (\"TEXT\" \"PLAIN\" (\"CHARSET\" \"ISO-8859-1\") NIL NIL \"QUOTED-PRINTABLE\" 1315 42 NIL NIL NIL NIL))\r\n", &r) == 0);
    mime_part_t *p = r.fetch.body;
    CHECK(p != NULL && strcmp(p->type, "text") == 0 && strcmp(p->subtype, "plain") == 0);
    CHECK(strcmp(p->charset, "ISO-8859-1") == 0 && strcmp(p->encoding, "quoted-printable") == 0);
    CHECK(p->size == 1315 && p->nkids == 0 && strcmp(p->section, "1") == 0 && p->filename[0] == '\0');
    imap_resp_free(&r);

    // Gmail style: mixed( alternative(plain, html), attachment ).
    const char *s =
        "* 2 FETCH (UID 6 BODYSTRUCTURE ("
        "((\"text\" \"plain\" (\"charset\" \"UTF-8\") NIL NIL \"7bit\" 120 3 NIL NIL NIL)"
        "(\"text\" \"html\" (\"charset\" \"UTF-8\") NIL NIL \"quoted-printable\" 640 12 NIL NIL NIL) \"alternative\" "
        "(\"boundary\" \"000000000000abc\") NIL NIL)"
        "(\"application\" \"pdf\" (\"name\" \"R\xC3\xA9sum\xC3\xA9.pdf\") \"<f_1>\" NIL \"base64\" 5000 NIL "
        "(\"attachment\" (\"filename\" \"=?UTF-8?B?UsOpc3Vtw6kucGRm?=\" \"size\" \"3700\")) NIL NIL) "
        "\"mixed\" (\"boundary\" \"000000000000def\") NIL NIL))\r\n";
    CHECK(parse(s, &r) == 0);
    p = r.fetch.body;
    CHECK(p && strcmp(p->type, "multipart") == 0 && strcmp(p->subtype, "mixed") == 0 && p->nkids == 2 && p->section[0] == '\0');
    if (p && p->nkids == 2) {
        mime_part_t *alt = &p->kids[0], *pdf = &p->kids[1];
        CHECK(strcmp(alt->subtype, "alternative") == 0 && alt->nkids == 2 && strcmp(alt->section, "1") == 0);
        CHECK(strcmp(alt->kids[0].section, "1.1") == 0 && strcmp(alt->kids[0].subtype, "plain") == 0 && alt->kids[0].size == 120);
        CHECK(strcmp(alt->kids[1].section, "1.2") == 0 && strcmp(alt->kids[1].subtype, "html") == 0 && strcmp(alt->kids[1].encoding, "quoted-printable") == 0);
        CHECK(strcmp(pdf->section, "2") == 0 && strcmp(pdf->type, "application") == 0 && pdf->size == 5000);
        CHECK(strcmp(pdf->disposition, "attachment") == 0 && strcmp(pdf->filename, "R\xC3\xA9sum\xC3\xA9.pdf") == 0);
        CHECK(strcmp(pdf->id, "<f_1>") == 0);
    }
    imap_resp_free(&r);

    // A message/rfc822 attachment is a leaf; name comes from the type parameters; extension data skipped.
    s = "* 3 FETCH (BODYSTRUCTURE ((\"text\" \"plain\" NIL NIL NIL \"7bit\" 5 1 NIL NIL NIL)"
        "(\"message\" \"rfc822\" (\"name\" \"fwd.eml\") NIL NIL \"7bit\" 900 "
        "(\"Mon, 1 Jan 2001 00:00:00 +0000\" \"s\" ((\"a\" NIL \"a\" \"b\")) NIL NIL ((\"c\" NIL \"c\" \"d\")) NIL NIL NIL \"<x>\") "
        "(\"text\" \"plain\" NIL NIL NIL \"7bit\" 100 4 NIL NIL NIL) 20 NIL (\"inline\" NIL) NIL NIL) \"mixed\" NIL NIL NIL))\r\n";
    CHECK(parse(s, &r) == 0);
    p = r.fetch.body;
    CHECK(p && p->nkids == 2 && strcmp(p->kids[1].type, "message") == 0 && strcmp(p->kids[1].filename, "fwd.eml") == 0);
    CHECK(p && strcmp(p->kids[1].disposition, "inline") == 0 && p->kids[1].nkids == 0 && p->kids[1].size == 900);
    imap_resp_free(&r);

    // Nested multipart: section numbers of a multipart inside a multipart.
    s = "* 4 FETCH (BODYSTRUCTURE (((\"text\" \"plain\" NIL NIL NIL \"7bit\" 1 1)(\"text\" \"html\" NIL NIL NIL \"7bit\" 2 1) \"alternative\")"
        "((\"image\" \"png\" NIL NIL NIL \"base64\" 3)(\"image\" \"gif\" NIL NIL NIL \"base64\" 4) \"related\") \"mixed\"))\r\n";
    CHECK(parse(s, &r) == 0);
    p = r.fetch.body;
    CHECK(p && p->nkids == 2 && strcmp(p->kids[1].kids[1].section, "2.2") == 0 && strcmp(p->kids[1].kids[1].subtype, "gif") == 0);
    imap_resp_free(&r);

    // The non-extensible BODY form.
    CHECK(parse("* 5 FETCH (BODY (\"text\" \"plain\" NIL NIL NIL \"7bit\" 10 1))\r\n", &r) == 0 && r.fetch.body && r.fetch.body->size == 10);
    imap_resp_free(&r);
}

static void test_body_data(void)
{
    imap_resp_t r;
    CHECK(parse("* 4 FETCH (UID 9 BODY[1.2] {12}\r\nhello\r\nworld FLAGS (\\Seen))\r\n", &r) == 0);
    CHECK(r.fetch.has_data && strcmp(r.fetch.section, "1.2") == 0 && r.fetch.data_len == 12);
    CHECK(memcmp(r.fetch.data, "hello\r\nworld", 12) == 0 && r.fetch.data[12] == '\0');
    CHECK(r.fetch.uid == 9 && r.fetch.flags == IMAP_F_SEEN);
    imap_resp_free(&r);

    CHECK(parse("* 4 FETCH (BODY[HEADER.FIELDS (DATE FROM)] {11}\r\nDate: x\r\n\r\n)\r\n", &r) == 0);
    CHECK(strcmp(r.fetch.section, "HEADER.FIELDS (DATE FROM)") == 0 && r.fetch.data_len == 11);
    imap_resp_free(&r);

    CHECK(parse("* 4 FETCH (BODY[TEXT]<0> \"abc\\\"d\")\r\n", &r) == 0 && r.fetch.data_len == 5 && strcmp(r.fetch.data, "abc\"d") == 0);
    imap_resp_free(&r);

    CHECK(parse("* 4 FETCH (BODY[1] NIL)\r\n", &r) == 0 && r.fetch.has_data && r.fetch.data_len == 0);
    imap_resp_free(&r);

    CHECK(parse("* 4 FETCH (BODY[1] {0}\r\n)\r\n", &r) == 0 && r.fetch.has_data && r.fetch.data_len == 0);
    imap_resp_free(&r);

    // A body with a NUL in it and with parentheses in it.
    {
        static const char raw[] = "* 4 FETCH (BODY[1] {6}\r\na\0)(\"b)\r\n";
        CHECK(imap_parse(raw, sizeof raw - 1, &r, NULL, 0) == 0 && r.fetch.data_len == 6 && r.fetch.data[1] == '\0');
        imap_resp_free(&r);
    }
}

static void test_bad(void)
{
    CHECK(bad("* 1 FETCH (UID 5\r\n"));                         // unbalanced
    CHECK(bad("* 1 FETCH (FLAGS (\\Seen\r\n"));
    CHECK(bad("* 1 FETCH (BODY[1] {50}\r\nshort)\r\n"));        // short literal
    CHECK(bad("* 1 FETCH (BODY[1] {5\r\nhello)\r\n"));          // bad literal head
    CHECK(bad("* 1 FETCH (BODY[1] {99999999999}\r\n)\r\n"));
    CHECK(bad("* 1 FETCH (UID abc)\r\n"));
    CHECK(bad("* 1 FETCH (ENVELOPE (NIL NIL))\r\n"));
    CHECK(bad("* 1 FETCH (BODYSTRUCTURE (\"text\" \"plain\" NIL NIL NIL \"7bit\" x))\r\n"));
    CHECK(bad("* 1 FETCH (X \"unterminated)\r\n"));
    CHECK(bad("* LIST (\\HasNoChildren \"/\" \"x\"\r\n"));
    CHECK(bad("* SEARCH 1 x\r\n"));
    CHECK(bad("A1\r\n"));
    CHECK(bad("A1 MAYBE fine\r\n"));
    CHECK(bad("A1 BYE no\r\n"));
    CHECK(bad("\r\n"));
    CHECK(bad(""));
    CHECK(bad("* \r\n"));
    CHECK(bad("* 1\r\n"));
    CHECK(bad("* 1 FETCH\r\n"));
    CHECK(bad("* 1 FETCH (X ((((((((((((((((((((((((1)))))))))))))))))))))))))\r\n"));   // too deep
    {   // Unbalanced in the middle of parsed data must not leak: run under valgrind/asan if available.
        imap_resp_t r;
        CHECK(imap_parse("* 1 FETCH (ENVELOPE (NIL NIL ((\"a\" NIL \"b\" \"c\")(\"d\" NIL \"e\" \"f\") NIL NIL NIL NIL NIL NIL NIL", 112, &r, NULL, 0) == -1);
    }
}

static void test_literal_len(void)
{
    CHECK(imap_literal_len("* 1 FETCH (BODY[1] {342}\r\n", 26) == 342);
    CHECK(imap_literal_len("* 1 FETCH (BODY[1] {0}\r\n", 24) == 0);
    CHECK(imap_literal_len("* 1 FETCH (BODY[1] {342}\n", 25) == 342);
    CHECK(imap_literal_len("A1 OK done\r\n", 12) == -1);
    CHECK(imap_literal_len("* 1 {x}\r\n", 9) == -1);
    CHECK(imap_literal_len("{}\r\n", 4) == -1);
    CHECK(imap_literal_len("", 0) == -1);
}

static void test_quote(void)
{
    char o[64];
    bool lit = true;
    CHECK(imap_quote("INBOX", o, sizeof o, &lit) == 7 && strcmp(o, "\"INBOX\"") == 0 && !lit);
    CHECK(imap_quote("a\"b\\c", o, sizeof o, &lit) == 9 && strcmp(o, "\"a\\\"b\\\\c\"") == 0 && !lit);
    CHECK(imap_quote("", o, sizeof o, &lit) == 2 && strcmp(o, "\"\"") == 0);
    CHECK(imap_quote("two\r\nlines", o, sizeof o, &lit) == 16 && lit && strcmp(o, "{10}\r\ntwo\r\nlines") == 0);
    CHECK(imap_quote("caf\xC3\xA9", o, sizeof o, &lit) == 10 && lit && strncmp(o, "{5}\r\n", 5) == 0);
    CHECK(imap_quote("abcdef", o, 8, &lit) == -1);              // needs 9
    CHECK(imap_quote("abcdef", o, 9, &lit) == 8);
    CHECK(imap_quote("a\"", o, 5, &lit) == -1);                 // needs 6
    CHECK(imap_quote("two\r\nlines", o, 10, &lit) == -1);
    CHECK(imap_quote("x", o, sizeof o, NULL) == 3);
}

static void test_tagged_roundtrip(void)
{
    imap_resp_t r;
    // A tagged response with a trailing literal-free text and no code.
    CHECK(parse("A99 OK Success\r\n", &r) == 0 && r.status == IMAP_OK && r.code[0] == '\0' && strcmp(r.text, "Success") == 0);
    imap_resp_free(&r);
    CHECK(parse("A5 OK [COPYUID 1 4:5 80:81] Done\r\n", &r) == 0 && strcmp(r.code, "COPYUID") == 0 && r.code_num == 1);
    imap_resp_free(&r);
}

int main(void)
{
    test_status();
    test_data();
    test_list();
    test_utf7();
    test_fetch_flags();
    test_envelope();
    test_bodystructure();
    test_body_data();
    test_bad();
    test_literal_len();
    test_quote();
    test_tagged_roundtrip();
    printf("test_imap_parse: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
