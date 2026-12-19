// IMAP4rev1 response parser for the mail library (task 8.18b). Pure C, no I/O:
// it is fed one whole response (a line plus the `{n}` literals it announces,
// ending with CRLF) and fills a struct. The client (8.18c) reads the socket,
// uses imap_literal_len() to know when a response is complete, and hands it here.
//
// All strings are UTF-8 and NUL-terminated; text that does not fit its field is
// cut at a character boundary. Free a parsed response with imap_resp_free().
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// ---- Message flags (FETCH FLAGS) ----
#define IMAP_F_SEEN     0x01u
#define IMAP_F_ANSWERED 0x02u
#define IMAP_F_FLAGGED  0x04u
#define IMAP_F_DELETED  0x08u
#define IMAP_F_DRAFT    0x10u
#define IMAP_F_RECENT   0x20u

// ---- LIST attributes ----
#define IMAP_L_NOSELECT     0x0001u
#define IMAP_L_NOINFERIORS  0x0002u
#define IMAP_L_MARKED       0x0004u
#define IMAP_L_UNMARKED     0x0008u
#define IMAP_L_HASCHILDREN  0x0010u
#define IMAP_L_HASNOCHILDREN 0x0020u
#define IMAP_L_TRASH        0x0040u
#define IMAP_L_SENT         0x0080u
#define IMAP_L_DRAFTS       0x0100u
#define IMAP_L_JUNK         0x0200u
#define IMAP_L_ALL          0x0400u
#define IMAP_L_ARCHIVE      0x0800u
#define IMAP_L_FLAGGED      0x1000u
#define IMAP_L_IMPORTANT    0x2000u

// ---- Body structure (FETCH BODYSTRUCTURE) ----
// One node of the MIME tree. A multipart node has children; a message/rfc822
// part is a leaf (it is fetched whole, as BODY[section]).
typedef struct mime_part {
    char type[24];          // lower case: "text", "multipart", "image", ...
    char subtype[40];       // lower case: "plain", "alternative", ...
    char charset[40];       // the Content-Type charset parameter, as sent ("" if none)
    char encoding[24];      // lower case Content-Transfer-Encoding: "7bit", "base64", ...
    char id[64];            // Content-ID, "" if none
    char disposition[16];   // lower case: "attachment", "inline" or ""
    char filename[256];     // decoded: the disposition's filename, else the type's name ("" if none)
    char section[24];       // IMAP section path ("1", "2.1"); "" for a multipart root
    uint32_t size;          // size in bytes of the encoded body (0 for a multipart)
    struct mime_part *kids; // children of a multipart (an array of nkids)
    size_t nkids;
} mime_part_t;

// ---- Envelope (FETCH ENVELOPE) ----
typedef struct {
    char name[96];          // display name, RFC 2047 decoded ("" if none)
    char addr[128];         // mailbox@host
} imap_addr_t;

typedef struct {
    imap_addr_t *v;         // up to 100 addresses; group markers are left out
    size_t n;
} imap_addrs_t;

typedef struct {
    char date[64];          // the Date header as sent
    char subject[256];      // decoded
    char message_id[256];
    char in_reply_to[256];
    imap_addrs_t from, reply_to, to, cc;
} imap_envelope_t;

// ---- One FETCH response ----
typedef struct {
    uint32_t seq;           // message sequence number
    uint32_t uid;           // 0 if absent
    bool has_flags;
    uint32_t flags;         // IMAP_F_*
    char internaldate[40];  // as sent ("17-Jul-1996 02:44:25 -0700"), "" if absent
    uint32_t size;          // RFC822.SIZE, 0 if absent
    bool has_envelope;
    imap_envelope_t env;
    mime_part_t *body;      // BODYSTRUCTURE tree, NULL if absent
    bool has_data;          // a BODY[section] item came with it
    char section[64];       // its section text ("1.2", "HEADER.FIELDS (DATE)", "" = whole)
    char *data;             // its bytes, NUL-terminated (not owned by the caller)
    size_t data_len;
} imap_fetch_t;

// ---- One LIST response ----
typedef struct {
    uint32_t attrs;         // IMAP_L_*
    char delim;             // hierarchy delimiter, 0 if NIL
    char raw[256];          // the name as the server sent it (modified UTF-7): use it in commands
    char name[256];         // the name decoded to UTF-8 (the raw name if it did not decode)
} imap_folder_t;

// ---- A parsed response ----
typedef enum { IMAP_TAGGED, IMAP_UNTAGGED, IMAP_CONTINUE } imap_kind_t;
typedef enum { IMAP_ST_NONE, IMAP_OK, IMAP_NO, IMAP_BAD, IMAP_PREAUTH, IMAP_BYE } imap_status_t;
typedef enum {
    IMAP_D_NONE,        // a status response or continuation: see status and text
    IMAP_D_EXISTS,      // num
    IMAP_D_RECENT,      // num
    IMAP_D_EXPUNGE,     // num
    IMAP_D_CAPABILITY,  // caps
    IMAP_D_FLAGS,       // mailbox flags: flags
    IMAP_D_LIST,        // folder
    IMAP_D_SEARCH,      // uids
    IMAP_D_FETCH,       // fetch
    IMAP_D_OTHER        // a kind this parser does not use (STATUS, ESEARCH, ...): ignored
} imap_data_t;

typedef struct {
    imap_kind_t kind;
    char tag[16];               // for IMAP_TAGGED
    imap_status_t status;       // OK/NO/BAD for a tagged response; also PREAUTH/BYE and untagged OK/NO/BAD
    char code[24];              // the `[CODE]` of a status response, upper case ("" if none)
    uint32_t code_num;          // its number (UIDVALIDITY, UIDNEXT, UNSEEN...) if has_code_num
    bool has_code_num;
    uint32_t code_num2;         // a second number after the first ([APPENDUID validity uid]) if has_code_num2
    bool has_code_num2;
    char text[256];             // human readable text of a status response or continuation
    imap_data_t data;
    uint32_t num;               // EXISTS/RECENT/EXPUNGE count or number
    uint32_t flags;             // IMAP_F_* for IMAP_D_FLAGS
    char *caps;                 // space separated CAPABILITY atoms (also from a `[CAPABILITY ...]` code)
    uint32_t *uids;             // SEARCH result
    size_t nuids;
    imap_folder_t folder;
    imap_fetch_t fetch;
} imap_resp_t;

// Parses one whole response buf[0..len). Returns 0 and fills *out, or -1 with
// errno = EPROTO and a reason in err (may be NULL), such as "unbalanced
// parenthesis" or "short literal"; *out is then empty and needs no free.
// Unknown untagged data is not an error: data is IMAP_D_OTHER.
int imap_parse(const char *buf, size_t len, imap_resp_t *out, char *err, size_t errlen);

// Frees what a parsed response owns and clears it. Safe on a zeroed struct.
void imap_resp_free(imap_resp_t *r);

// If the response bytes line[0..len) end with a literal announcement `{n}` CRLF,
// returns n (the client must read n more bytes, then the rest of the line);
// otherwise -1.
long imap_literal_len(const char *line, size_t len);

// True if `name` is one of the space separated atoms in caps (case-blind).
bool imap_has_cap(const char *caps, const char *name);

// Modified UTF-7 (RFC 3501 5.1.3) folder name to UTF-8. Returns the length
// written, or -1 for a malformed name (out then holds nothing useful).
long imap_utf7_decode(const char *in, char *out, size_t size);

// Writes `in` as an IMAP argument: a quoted string, or a literal when the text
// has CR, LF or bytes above 0x7F. For a literal, out holds `{n}\r\n` followed by
// the data and *literal is true: the client must send up to and including the
// first CRLF, wait for the `+` continuation, then send the rest. Returns the
// length written, or -1 if out is too small.
long imap_quote(const char *in, char *out, size_t size, bool *literal);

// Frees a BODYSTRUCTURE tree (the root and everything under it).
void imap_part_free(mime_part_t *root);
