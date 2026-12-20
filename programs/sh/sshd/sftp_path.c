#include "sftp_path.h"
#include <string.h>

int sp_canon(const char *home, const char *path, size_t len, char *out, size_t cap)
{
	if (cap < 2 || home == NULL || home[0] != '/')
		return -1;
	size_t hl = strlen(home);
	// Work on the joined text "home/path" (or just the absolute path), one part at a time.
	char *o = out;
	size_t olen = 0;           // bytes in out, without the NUL
	out[0] = '\0';
	for (int pass = 0; pass < 2; pass++) {
		const char *s;
		size_t n;
		if (pass == 0) {
			if (len > 0 && path[0] == '/')
				continue;           // absolute: home is not used
			s = home; n = hl;
		} else {
			s = path; n = len;
		}
		size_t i = 0;
		while (i < n) {
			while (i < n && s[i] == '/')
				i++;
			size_t b = i;
			while (i < n && s[i] != '/')
				i++;
			size_t pl = i - b;
			if (pl == 0 || (pl == 1 && s[b] == '.'))
				continue;
			if (pl == 2 && s[b] == '.' && s[b + 1] == '.') {
				while (olen > 0 && o[olen - 1] != '/')
					olen--;
				if (olen > 0)
					olen--;     // the '/' before the part
				o[olen] = '\0';
				continue;
			}
			if (olen + 1 + pl + 1 > cap)
				return -1;
			o[olen++] = '/';
			memcpy(o + olen, s + b, pl);
			olen += pl;
			o[olen] = '\0';
		}
	}
	if (olen == 0) {
		o[0] = '/';
		o[1] = '\0';
	}
	return 0;
}

static int is_under(const char *p, const char *dir)
{
	size_t n = strlen(dir);
	return strncmp(p, dir, n) == 0 && (p[n] == '\0' || p[n] == '/');
}

int sp_writable(const char *canon, const char **why)
{
	if (strcmp(canon, "/") == 0) {
		if (why) *why = "/ is read-only";
		return 0;
	}
	if (strchr(canon + 1, '/') == NULL && strcmp(canon, "/sd") != 0 && strcmp(canon, "/sys") != 0) {
		if (why) *why = "/ is read-only";      // nothing but sd and sys lives in /
		return 0;
	}
	if (is_under(canon, "/sys")) {
		if (why) *why = "/sys is read-only";
		return 0;
	}
	return 1;
}

int sp_is_mount(const char *canon)
{
	return strcmp(canon, "/") == 0 || strcmp(canon, "/sd") == 0 || strcmp(canon, "/sys") == 0;
}

int sp_join(const char *dir, const char *name, char *out, size_t cap)
{
	size_t dl = strlen(dir), nl = strlen(name);
	int slash = !(dl == 1 && dir[0] == '/');
	if (dl + slash + nl + 1 > cap)
		return -1;
	memcpy(out, dir, dl);
	if (slash)
		out[dl++] = '/';
	memcpy(out + dl, name, nl + 1);
	return 0;
}
