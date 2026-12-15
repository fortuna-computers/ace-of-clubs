/* ace: git's credential callback on the Ace (task 14.24c), in place of
 * lg2's (common.c). Credentials come from $HOME/.git-credentials, in git's
 * store format (one URL per line, user and password percent-encoded:
 * https://user:token@github.com), read only. The first line whose scheme,
 * host and port match, and whose path (if it has one) is a prefix of the
 * remote's, wins. With no match, it asks once on the terminal (the password
 * not echoed) and saves nothing. A second call for the same URL means the
 * server refused what we gave: that ends the command. */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#include <git2.h>
#include <git2/sys/errors.h>

#include "common.h"

#define FIELD_MAX 256

typedef struct {
	char scheme[16];
	char user[FIELD_MAX];
	char pass[FIELD_MAX];
	char host[FIELD_MAX];
	char port[8];
	char path[FIELD_MAX];
} cred_url;

/* Volatile writes so the compiler keeps the wipe of a dead buffer. */
static void wipe(void *p, size_t n)
{
	volatile unsigned char *v = p;
	while (n--)
		*v++ = 0;
}

void url_without_userinfo(char *out, size_t size, const char *url)
{
	const char *p = strstr(url, "://"), *host_end, *at = NULL;

	if (!p) {
		snprintf(out, size, "%s", url);
		return;
	}
	p += 3;
	host_end = p + strcspn(p, "/");
	for (const char *q = p; q < host_end; q++)
		if (*q == '@')
			at = q;   /* the last '@', as parse_url */
	if (!at) {
		snprintf(out, size, "%s", url);
		return;
	}
	snprintf(out, size, "%.*s%s", (int)(p - url), url, at + 1);
}

static int hexval(int c)
{
	if (c >= '0' && c <= '9') return c - '0';
	c = tolower(c);
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	return -1;
}

/* Copies s[0..n) into out, percent-decoded. -1 when it doesn't fit. */
static int decode(char *out, size_t size, const char *s, size_t n)
{
	size_t o = 0;

	for (size_t i = 0; i < n; i++) {
		int c = (unsigned char)s[i];
		if (c == '%' && i + 2 < n && hexval(s[i + 1]) >= 0 && hexval(s[i + 2]) >= 0) {
			c = hexval(s[i + 1]) * 16 + hexval(s[i + 2]);
			i += 2;
		}
		if (o + 1 >= size)
			return -1;
		out[o++] = (char)c;
	}
	out[o] = '\0';
	return 0;
}

/* Splits scheme://[user[:pass]@]host[:port][/path]. The port defaults to
 * the scheme's; the path loses its trailing slashes. 0, or -1 if malformed. */
static int parse_url(cred_url *u, const char *s)
{
	const char *p = strstr(s, "://"), *auth_end, *host, *host_end, *colon;

	memset(u, 0, sizeof(*u));
	if (!p || (size_t)(p - s) >= sizeof(u->scheme))
		return -1;
	for (size_t i = 0; s + i < p; i++)
		u->scheme[i] = (char)tolower((unsigned char)s[i]);
	p += 3;

	host_end = p + strcspn(p, "/");
	auth_end = NULL;
	for (const char *q = p; q < host_end; q++)
		if (*q == '@')
			auth_end = q;   /* the last '@': a token never holds a raw one */
	host = p;
	if (auth_end) {
		colon = memchr(p, ':', (size_t)(auth_end - p));
		if (decode(u->user, sizeof(u->user), p, (size_t)((colon ? colon : auth_end) - p)) < 0)
			return -1;
		if (colon && decode(u->pass, sizeof(u->pass), colon + 1, (size_t)(auth_end - colon - 1)) < 0)
			return -1;
		host = auth_end + 1;
	}

	colon = memchr(host, ':', (size_t)(host_end - host));
	if (decode(u->host, sizeof(u->host), host, (size_t)((colon ? colon : host_end) - host)) < 0 || !u->host[0])
		return -1;
	for (char *c = u->host; *c; c++)
		*c = (char)tolower((unsigned char)*c);
	if (colon) {
		if ((size_t)(host_end - colon - 1) >= sizeof(u->port))
			return -1;
		memcpy(u->port, colon + 1, (size_t)(host_end - colon - 1));
	} else {
		strcpy(u->port, strcmp(u->scheme, "https") == 0 ? "443" : "80");
	}

	if (decode(u->path, sizeof(u->path), host_end, strlen(host_end)) < 0)
		return -1;
	for (size_t n = strlen(u->path); n > 0 && u->path[n - 1] == '/'; n--)
		u->path[n - 1] = '\0';
	return 0;
}

/* Does the stored line `c` apply to the remote `r`? A path in the line must
 * be the remote's path or a leading part of it, ending at a '/'. */
static int matches(const cred_url *c, const cred_url *r)
{
	size_t n = strlen(c->path);

	if (strcmp(c->scheme, r->scheme) || strcmp(c->host, r->host) || strcmp(c->port, r->port))
		return 0;
	if (!c->user[0])
		return 0;
	return n == 0 || (strncmp(c->path, r->path, n) == 0 && (r->path[n] == '\0' || r->path[n] == '/'));
}

/* The first matching line of $HOME/.git-credentials, into *out. */
static int from_store(cred_url *out, const cred_url *remote)
{
	const char *home = getenv("HOME");
	char path[FIELD_MAX], line[4 * FIELD_MAX];
	int found = 0;
	FILE *f;

	if (!home || snprintf(path, sizeof(path), "%s/.git-credentials", home) >= (int)sizeof(path))
		return 0;
	if ((f = fopen(path, "r")) == NULL)
		return 0;
	while (!found && fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = '\0';
		if (line[0] && parse_url(out, line) == 0 && matches(out, remote))
			found = 1;
	}
	fclose(f);
	wipe(line, sizeof(line));
	if (!found)
		wipe(out, sizeof(*out));   /* the last line read, not a match */
	return found;
}

/* One line from the terminal, without its newline, echoed or not. */
static int prompt(const char *question, char *buf, size_t size, int echo)
{
	struct termios saved, quiet;
	int restore = 0, ok;

	fputs(question, stderr);
	fflush(stderr);
	if (!echo && tcgetattr(STDIN_FILENO, &saved) == 0) {
		quiet = saved;
		quiet.c_lflag &= ~(tcflag_t)ECHO;
		restore = tcsetattr(STDIN_FILENO, TCSANOW, &quiet) == 0;
	}
	ok = fgets(buf, (int)size, stdin) != NULL;
	if (restore) {
		tcsetattr(STDIN_FILENO, TCSANOW, &saved);
		fputc('\n', stderr);
	}
	if (!ok)
		return -1;
	buf[strcspn(buf, "\r\n")] = '\0';
	return 0;
}

/* The message names the URL without the user and password it may hold. */
static int fail(const char *what, const char *url)
{
	char msg[2 * FIELD_MAX], shown[2 * FIELD_MAX];

	url_without_userinfo(shown, sizeof(shown), url);
	snprintf(msg, sizeof(msg), "%s for %s", what, shown);
	git_error_set_str(GIT_ERROR_HTTP, msg);
	return GIT_EAUTH;
}

int cred_acquire_cb(git_credential **out,
		const char *url,
		const char *username_from_url,
		unsigned int allowed_types,
		void *payload)
{
	/* One git command, one thread: the URL of the last answer is enough to
	 * tell a retry (the server refused it) from a first ask. Kept without
	 * its user and password, so no secret outlives the call. */
	static char asked[2 * FIELD_MAX];
	cred_url remote, found;
	char question[2 * FIELD_MAX], bare[2 * FIELD_MAX];
	int error;

	UNUSED(payload);

	if (!(allowed_types & GIT_CREDENTIAL_USERPASS_PLAINTEXT))
		return fail("no supported authentication (user and password only)", url);
	url_without_userinfo(bare, sizeof(bare), url);
	if (strcmp(asked, bare) == 0)
		return fail("authentication failed", url);
	snprintf(asked, sizeof(asked), "%s", bare);
	if (parse_url(&remote, url) < 0) {
		wipe(&remote, sizeof(remote));
		return fail("cannot read the URL", url);
	}
	wipe(remote.pass, sizeof(remote.pass));   /* only the store or the user give one */

	if (!from_store(&found, &remote)) {
		if (!isatty(STDIN_FILENO))
			return fail("no credentials in $HOME/.git-credentials (and no terminal to ask)", url);
		found = remote;
		if (username_from_url && username_from_url[0]) {
			snprintf(found.user, sizeof(found.user), "%s", username_from_url);
		} else {
			snprintf(question, sizeof(question), "Username for '%s://%s': ", remote.scheme, remote.host);
			if (prompt(question, found.user, sizeof(found.user), 1) < 0)
				return fail("no user name given", url);
		}
		snprintf(question, sizeof(question), "Password for '%s://%s@%s': ",
			 remote.scheme, found.user, remote.host);
		if (prompt(question, found.pass, sizeof(found.pass), 0) < 0) {
			wipe(&found, sizeof(found));
			return fail("no password given", url);
		}
	}

	error = git_credential_userpass_plaintext_new(out, found.user, found.pass);
	wipe(&found, sizeof(found));
	return error;
}
