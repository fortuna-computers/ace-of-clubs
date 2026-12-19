# Plan: the mail library back (17.4a, 17.4b)

Goal: bring `sdk/mail/` back from 8.18 (removed in 48b938a) with its host tests and doc page,
and add what the new app needs: `imap_append` (drafts) in 17.4a, in-memory parts and drafts
in the composer in 17.4b. No program uses it yet (17.4c1 does).

Decisions: `modules/apps/mail.md` "E-mail (17.4)". The library's as-built rules (errors,
limits) are in `git show 48b938a^:.claude/modules/apps/mail.md` ("8.18a-g as built"); its
behavior page is `git show 48b938a^:doc/developer/mail.md`. Read the old file with
`git show 48b938a^:<path>`; restore one with `git checkout 48b938a^ -- <path>`.

## 17.4a: MIME and IMAP. Effort M.

1. Restore with `git checkout 48b938a^ --`: `sdk/mail/mime.[ch]`, `imap_parse.[ch]`,
   `mail_conn.[ch]`, `imap.[ch]`, `sdk/mail/test/test_mime.c`, `test_imap_parse.c`,
   `test_imap.c`, and `sdk/util/b64.[ch]`.
2. `b64`: move from `programs/sh/ssh/` to `sdk/util/` as 8.18a did (delete
   `programs/sh/ssh/b64.[ch]`; ssh's fingerprint code was split into
   `programs/sh/ssh/fingerprint.[ch]` then: `git show 48b938a -- programs/sh/ssh kernel/main/rom.cmake
   test/host.mk` shows both sides). Build variable `ACE_UTIL_B64` in `sdk/ace.mk` and
   `sdk/ace-program.cmake`; ssh's `program_sources` and `test_ssh_*` blocks use it again.
   `doc/developer/util.md` gets its `<b64.h>` section back (same diff).
3. Build: `ACE_MAIL` in `sdk/ace.mk` and `sdk/ace-program.cmake` with `-I .../sdk/mail` in the
   include lists (the removed lines are in `git show 48b938a -- sdk/ace.mk sdk/ace-program.cmake`).
   In 17.4a it lists only `mime.c imap_parse.c mail_conn.c imap.c ${ACE_UTIL_B64} ${ACE_UTIL_NET}`;
   17.4b adds `smtp.c compose.c`. Host test blocks `test_mime`, `test_imap_parse`, `test_imap` in
   `test/host.mk` (same diff). Fix whatever no longer builds against today's tree (e.g. `net_util`
   or the TLS stub in `sdk/http/test/include` changed since 48b938a): note each fix in the commit.
4. New `imap_append` in `imap.[ch]`:
   ```c
   // APPEND msg[0..len) to a folder (raw name) with flags ("\\Draft \\Seen", or ""
   // for none). *uid gets the new message's UID when the server answers with
   // APPENDUID (UIDPLUS), else 0; uid may be NULL. Sent as a synchronizing
   // literal: the command, then the bytes after the server's "+". Errors as the
   // other calls (NO: ENOENT; a folder name that cannot be quoted: EINVAL).
   int imap_append(imap_t *m, const char *raw_folder, const char *flags,
                   const char *msg, size_t len, uint32_t *uid);
   ```
   The tagged OK's `[APPENDUID <validity> <uid>]` response code: parse it in `imap_parse` if the
   tagged status already keeps its code text, else in `imap.c` from the status text. Check what
   `imap_resp_t` keeps before choosing (cite it in the commit).
5. Tests in `test_imap.c` (the fake server thread): APPEND with UIDPLUS (uid returned), without
   (uid 0), the server refusing the literal (NO before "+": ENOENT, no bytes sent), a NO after
   the bytes (ENOENT), the connection dropped mid-literal (EIO, later calls EIO), a folder name
   with a quote (quoted correctly) and with a control character (EINVAL).
6. LIST special-use: check that `IMAP_L_TRASH/SENT/DRAFTS/ALL/ARCHIVE` are set for both the
   RFC 6154 attributes and Gmail's (`[Gmail]/Drafts` comes with `\Drafts`); add a
   `test_imap_parse` case for a Gmail LIST if none covers it.
7. Docs: restore `doc/developer/mail.md` from `48b938a^`, keep only the MIME and IMAP sections
   in this commit (SMTP and compose come in 17.4b), add `imap_append`; list it again in
   `doc/README.md` and wherever 48b938a removed links to it (`git show 48b938a -- doc/`).
8. `.claude/modules/apps/mail.md`: write the Code map (library files and tests, `ACE_MAIL`,
   `ACE_UTIL_B64`); `.claude/design.md` module index gets the row
   `| [E-mail](modules/apps/mail.md) | sdk/mail/ (MIME, IMAP, SMTP, compose) and the GUI client mail (17.4). |`.
   Move the provisional picks under mail.md "Open" to OPEN_QUESTIONS "E-mail (17.4)".

Test: `make test` (the three host tests), `make` in `kernel/` (ssh links with the moved b64),
board: `ssh.t` only (b64 moved under it).

## 17.4b: SMTP and the composer. Effort S.

1. Restore `sdk/mail/smtp.[ch]`, `compose.[ch]`, `test/test_smtp.c`, `test/test_compose.c`;
   add them to `ACE_MAIL` and `test/host.mk` (`test_smtp`, `test_compose`).
2. In-memory parts in `compose.h` (the app forwards the original's attachments and reopens
   drafts with theirs, without writing files):
   ```c
   typedef struct {
       const char *name;           // file name shown, UTF-8
       const char *type;           // "image/png"; NULL: compose_mime_type(name)
       const void *data;
       size_t len;
   } compose_part_t;
   ```
   `compose_t` gains `const compose_part_t *parts; size_t nparts;` sent after the file
   attachments, both counting toward `COMPOSE_MAX_ATTACH`.
3. `compose_t` gains `bool draft`: no recipient is allowed (To and Cc may be empty), the
   Message-ID still made. A bad address is still EINVAL. Also `const char *message_id`: NULL
   makes a new one (today's behavior); set, it is used as is (a draft saved again keeps its
   Message-ID, which is how a server without UIDPLUS finds the old copy).
4. Tests in `test_compose.c`: a memory part (base64, its name, given and guessed type), memory
   plus file parts over the cap (EFBIG), a draft with no recipient (built), not a draft with
   no recipient (EINVAL), a given Message-ID kept, a NULL one made.
5. Docs: `doc/developer/mail.md` gets the SMTP and compose sections back, with the new fields.
   mail.md Code map: add the two files.

Test: `make test`; `make` in `kernel/` (nothing links `ACE_MAIL` yet: also build the SDK
example or a throwaway program that lists it, to see it cross-compiles, then remove it).
No board run needed (no program uses the library).
