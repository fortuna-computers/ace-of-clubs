/* The Ace's additions to libgit2 (task 14.24c). See README.ace and
 * doc/developer/libgit2.md. */
#ifndef ACE_LIBGIT2_H
#define ACE_LIBGIT2_H

/* Registers the Ace's TLS stream (tls_stream.c) for https:// remotes.
 * Call it once, after git_libgit2_init(). Returns 0, or a libgit2 error
 * code (git_error_last() says why). */
int ace_libgit2_init(void);

#endif
