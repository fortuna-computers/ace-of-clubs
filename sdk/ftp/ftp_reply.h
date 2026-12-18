// FTP server replies, SDK FTP library (17.2a1): assembling replies from bytes, and reading
// the numbers out of EPSV, PASV and FEAT replies. No I/O. Host-tested.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define FTP_REPLY_MAX 2048                 // text kept per reply; the rest is dropped

typedef struct {
    int code;                              // 100-599
    char text[FTP_REPLY_MAX];              // the lines' text, codes and dashes removed, joined by '\n'
    // private: the line being assembled, multi-line state
    char line[1024];
    size_t line_len;
    size_t text_len;
    int multi;                             // the code of an open multi-line reply, else 0
    bool finished;                         // a whole reply is in code/text
} ftp_reply;

void ftp_reply_init(ftp_reply *r);

// Consume up to len bytes; returns how many were used. *done = true when a whole reply
// is in r (the rest of buf is the next reply's). -1 with errno EPROTO for a line that
// doesn't start with three digits (multi-line inner lines excepted) or a code outside 100-599.
int ftp_reply_feed(ftp_reply *r, const char *buf, size_t len, bool *done);

// "229 Entering Extended Passive Mode (|||6446|)" -> 6446; -1 (EPROTO) if malformed.
int ftp_parse_epsv(const char *text);

// "227 Entering Passive Mode (h1,h2,h3,h4,p1,p2)" -> the port (p1*256+p2); the address is
// ignored (DECISIONS). -1 (EPROTO) if malformed, a number over 255, or port 0.
int ftp_parse_pasv(const char *text);

// FEAT's reply text: bit flags of what the session uses.
enum { FTP_FEAT_MLSD = 1, FTP_FEAT_UTF8 = 2, FTP_FEAT_SIZE = 4, FTP_FEAT_EPSV = 8 };
unsigned ftp_parse_feat(const char *text);
