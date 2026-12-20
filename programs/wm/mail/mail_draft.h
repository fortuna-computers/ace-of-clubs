// mail_draft: what the mail client needs to know about drafts kept on the server (17.4c5).
// Pure: no UI, no network. Host-tested.
#ifndef MAIL_DRAFT_H
#define MAIL_DRAFT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What a draft in the Drafts folder gives back to the Compose window.
typedef struct {
    char to[2048], cc[2048];
    char subject[320];          // decoded
    char in_reply_to[320], references[1280];
    char message_id[320];       // "" when the draft has none
} draft_fields_t;

// Reads the fields of a draft from its header block hdrs[0..hlen) (raw, as the server sent it).
void draft_read(const char *hdrs, size_t hlen, draft_fields_t *out);

// Saving a draft again leaves an older copy on the server. Which UIDs to delete:
// - newuid known (the server said APPENDUID): only `prev`, the copy saved before (0: none).
// - newuid 0 (no UIDPLUS): `found` is the answer of UID SEARCH HEADER Message-ID <id>, ascending;
//   every UID but the highest (the copy just appended is the newest) is old.
// Fills out[0..max) and returns the count. draft_needs_search tells which case the caller is in.
size_t draft_stale(uint32_t prev, uint32_t newuid, const uint32_t *found, size_t nfound, uint32_t *out, size_t max);
bool draft_needs_search(uint32_t newuid);

// A new Message-ID ("<draft.N.T@ace>") for the first save of a draft; `n` makes two drafts of
// the same second differ. Written to out[0..size).
void draft_new_id(unsigned n, long now, char *out, size_t size);

#endif
