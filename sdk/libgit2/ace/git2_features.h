/* libgit2's build features for the Ace, written by hand in place of the
 * header CMake generates from src/util/git2_features.h.in (task 14.24b).
 * Anything not defined here is off. See README.ace. */
#ifndef INCLUDE_features_h__
#define INCLUDE_features_h__

/* GIT_THREADS off: one thread per git command; libgit2's locks become no-ops. */

/* The ESP32-S3 is a 32-bit CPU. */
#define GIT_ARCH_32 1

/* No GIT_USE_NSEC / GIT_USE_STAT_MTIM*: our struct stat has whole seconds only. */

/* futimens exists (as a no-op shim in compat.c): libgit2 calls it to touch the
 * index's timestamp, which only matters for its racy-entry checks. */
#define GIT_USE_FUTIMENS 1

/* Regular expressions: the bundled PCRE2 (deps/pcre2). */
#define GIT_REGEX_BUILTIN 1

/* newlib's qsort_r (exported in 14.24a) is the GNU one: cmp(a, b, arg). */
#define GIT_QSORT_GNU

/* No GIT_SSH: no libssh2, and no fork for an ssh program. */
/* No GIT_NTLM / GIT_GSSAPI: Basic authentication only. */
/* No GIT_HTTPS backend: 14.24c registers our own TLS stream (ace_tls). */

/* HTTP parsing: the bundled llhttp (deps/llhttp). */
#define GIT_HTTPPARSER_BUILTIN 1

/* SHA-1 with collision detection (src/util/hash/sha1dc). */
#define GIT_SHA1_COLLISIONDETECT 1
/* libgit2 always builds a SHA-256 backend: the builtin one (hash/rfc6234).
 * SHA-256 repositories stay off (include/git2/experimental.h, as shipped). */
#define GIT_SHA256_BUILTIN 1

/* zlib: ours (sdk/zlib, ACE_ZLIB). */
#define GIT_COMPRESSION_ZLIB 1

/* No GIT_RAND_GETENTROPY / GETLOADAVG: the seed comes from the time and pid. */

/* No mmap: libgit2 reads pack windows and files into malloc'd buffers (posix.c). */
#define NO_MMAP 1

/* Socket timeouts through poll() (sdk/include/poll.h). */
#define GIT_IO_POLL 1

#endif
