# Gemini (`sdk/gemini/`, `/sys/wm/gemini`, task 17.19)

The Gemini library `sdk/gemini/` and the GUI browser `gemini` (`programs/wm/gemini/`). Behavior: `doc/developer/lib-gemini.md` (the library) and `doc/user/apps/gui/gemini.md` (the program), written by 17.19b and 17.19c1. The certificate fingerprint it relies on is in `<ace/tls.h>` (networking.md "TLS certificate fingerprint (17.19a)").

## Code map

(Extended by each 17.19 subtask.)

- `sdk/gemini/` (recipe `ACE_GEMINI`; page `doc/developer/lib-gemini.md`), 17.19b:
  - `gemini_url.[ch]`: parse, format, RFC 3986 resolve, scheme, query encode.
  - `gemini_resp.[ch]`: header parse, status text, MIME and charset of the meta.
  - `gemini_text.[ch]`: the gemtext line classifier (`gemini_text_next`).
  - `gemini_known.[ch]`: the TOFU store (load, save, check, set).
  - `gemini_net.[ch]`: `gemini_fetch` (connect, TLS without verify, trust callback, header, body into a sink) and `gemini_mem_sink`.
  - `test/test_gemini_lib.c`: host test of all but the fetch (`make test`, `test_gemini_lib`).
- `programs/wm/gemini/` (`/sys/wm/gemini`; page `doc/user/apps/gui/gemini.md`), 17.19c1:
  - `gemini.c`: `main`, window, toolbar, menus, `fetch`/`on_msg` (statuses 1x/2x/3x/4x-6x), `show`/`commit` (a `gpage_t` carries Markdown, raw body and info), links (`follow`), known-hosts load, `remember`/`store_cert`, 17.19c2: `answer_changed` (the certificate dialog), `page_info`, Save (`save_page`, `offer_save`, `start_save`/`finish_save`), image pages (`show_image`, `on_image`), Find.
  - `gemini_info.[ch]`: `gemini_pageinfo_t` and the Page Info text, pure (`test_gemini_info`).
  - `gemini_job.[ch]`: one fetch on a 16 KB thread (memory and file modes), a private copy of the known-hosts list, `GJ_UNTRUSTED` for a changed certificate.
  - `gemini_md.[ch]`: gemtext to Markdown (`gmd_page`, `gmd_plain`, `gmd_error`, `gmd_notice`, `gmd_image`), pure.
  - `gemini_marks.[ch]` (17.19d): the Bookmarks menu over `sdk/util/bookmarks` (`$HOME/.gemini-bookmarks`, ROM defaults `programs/etc/gemini/bookmarks` through `bm_load_or_default`); `gmd_title` in `gemini_md.c` gives the default name (the first heading).
  - `gemini_hist.[ch]`: Back/Forward stacks (50 entries, 2 MB of Markdown each; each entry keeps its `gemini_pageinfo_t`), pure.
  - `test/test_gemini_md.c`, `test/test_gemini_hist.c`, `test/test_gemini_info.c` (host); board `test/board/geminiwin.t`.
- `programs/tests/gemfetch/gemfetch.c`: `/sd/tests/gemfetch [-k FILE] URL`; board tests `test/board/gemini.t` (no network) and `test_gemini.py` (a Python TLS server on the Pi).

## Decisions

- **2026-12-19, Gemini browser (17.19).** Andre's choices:
  - **Library and program, like Gopher:** `sdk/gemini/` (recipe `ACE_GEMINI`) holds URLs, the response header, the gemtext parser, the known-hosts store and the fetch; the window program `gemini` (`/sys/wm/gemini`; no terminal client, so the plain name is free) copies `gopherwin`'s layout: a fetch worker on a thread with a message pipe, Back/Forward history, pages turned into Markdown for `ui_view`, Find, Save, a Bookmarks menu. Why: one protocol per program, a small change to nothing that is finished. Rejected: teaching `gopherwin` `gemini://` (one "small internet" browser): a large change to a done program, mixed bookmarks.
  - **Trust on first use (TOFU):** connect with `ACE_TLS_NO_VERIFY` (SNI is still sent) and pin each `host:port`'s certificate SHA-256 in `~/.gemini-known-hosts` (`host:port<TAB>sha256 hex<TAB>not_after`). First visit: stored. A different fingerprint: a dialog "Certificate changed (the old one expires DATE). Trust the new one?"; Yes stores it and fetches again, No shows an error page. If the stored certificate had already expired, the new one is taken without asking and a stderr line says so. The fingerprint is of the whole DER certificate. Why: nearly every capsule is self-signed, so the CA bundle would refuse them; TOFU is the Gemini spec's advice, as `ssh`'s known_hosts. Rejected: no check at all (anyone in the path can read and change pages unseen).
  - **The worker never asks:** it checks the fingerprint against a copy of the store read at fetch start, before sending the request, and stops with "untrusted" plus the new fingerprint; only the UI thread asks and writes the file.
  - **Status codes:** 10/11 an input box (11 masked), then the same URL with `?` and the percent-encoded answer; 3x followed up to 5 times, only to `gemini://` (else an error page naming the target); 4x/5x an error page with the code's meaning and the server's meta text; 6x "Client certificates are not supported" (no client certificates).
  - **Content:** `text/gemini` to Markdown (headings, `*` lists, `>` quotes, preformatted blocks as code blocks with the alt text dropped, each text line its own paragraph, each link line a paragraph of one link); other `text/*` as a code block; `image/*` in place as a one-image page, as `gopherwin` 17.1g; anything else through the Save dialog. Bytes that are not UTF-8 read as Latin-1. 1 MB cap, as Gopher. Emoji are drawn as the font has them (no substitution).
  - **Other schemes:** `gopher://` opens `gopherwin URL`, `http(s)://` opens `web URL` when `/sys/wm/web` exists (17.5), else the URL is shown on the status line and copied, as `gopherwin`'s `h` items; other schemes: the URL is shown and copied. `gopherwin` and `web` open `gemini://` links with `gemini URL` (17.19d).
  - **Home:** config `gemini.home`, default `gemini://geminiprotocol.net/`; a URL argument wins.
  - **Page > Info:** URL, status and meta, TLS version and cipher, certificate subject, fingerprint, trust state ("first seen", "known", "changed, accepted", "replaced an expired one").
  - **Bookmarks:** the shared list and Organize dialog, `~/.gemini-bookmarks`, ten defaults from ROM `/sys/etc/gemini/bookmarks` through `bm_load_or_default` (ui.md "Bookmark descriptions and ROM defaults (17.18)"). The ten were checked from the PC on 2026-12-19 (all `20 text/gemini`); dropped then: `tlgs.one` (a 20,736-bit RSA key, over mbedTLS's 8,192), Antenna at `warmedal.se` (no answer).
  - **Tests:** host tests for the pure parts; a Python Gemini server on the Pi over Wi-Fi (`test/board/test_gemini.py`, like `test_tls.py`) driving a small ROM test program `/sys/tests/gemfetch`; `gemini.t` for the window's usage and start; the window and the ten capsules by hand.
