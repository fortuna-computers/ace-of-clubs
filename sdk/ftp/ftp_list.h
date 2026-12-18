// FTP directory listings, SDK FTP library (17.2a1): one line of an MLSD or a LIST listing
// into an entry. No I/O. Host-tested.
#pragma once
#include <stdint.h>
#include <time.h>

typedef enum { FTP_FILE, FTP_DIR, FTP_LINK, FTP_OTHER } ftp_type;

typedef struct {
    char *name;       // malloc'd, as the server sent it (UTF-8 or bytes)
    ftp_type type;
    int64_t size;     // -1: unknown
    time_t mtime;     // UTC; 0: unknown
} ftp_entry;

// One line of a listing into e (name malloc'd). 1 = an entry, 0 = a line to skip silently
// (MLSD "cdir"/"pdir", LIST "total N", ".", ".."), -1 = a line that matches no format
// (counted by the caller). ENOMEM is -1 with errno ENOMEM.
int ftp_list_parse_mlsd(const char *line, ftp_entry *e);
int ftp_list_parse_line(const char *line, time_t now, ftp_entry *e);   // LIST: Unix, then DOS

void ftp_entries_free(ftp_entry *v, int n);
