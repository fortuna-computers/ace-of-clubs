#include "sftp.h"
#include "sftp_path.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { T_INIT = 1, T_VERSION, T_OPEN, T_CLOSE, T_READ, T_WRITE, T_LSTAT, T_FSTAT, T_SETSTAT, T_FSETSTAT,
       T_OPENDIR, T_READDIR, T_REMOVE, T_MKDIR, T_RMDIR, T_REALPATH, T_STAT, T_RENAME, T_READLINK, T_SYMLINK,
       T_STATUS = 101, T_HANDLE, T_DATA, T_NAME, T_ATTRS, T_EXTENDED = 200 };
enum { S_OK = 0, S_EOF, S_NO_SUCH_FILE, S_DENIED, S_FAILURE, S_BAD_MESSAGE, S_NO_CONN, S_CONN_LOST, S_UNSUPPORTED };
enum { PF_READ = 1, PF_WRITE = 2, PF_APPEND = 4, PF_CREAT = 8, PF_TRUNC = 0x10, PF_EXCL = 0x20 };
enum { A_SIZE = 1, A_UIDGID = 2, A_PERM = 4, A_TIME = 8, A_EXT = 0x80000000u };
enum { H_FREE, H_FILE, H_DIR, H_ROOT };

#define DIR_BATCH 32
#define POSIX_RENAME "posix-rename@openssh.com"

typedef struct {
	int kind;
	int fd;
	int append;
	int pos;                 // H_ROOT: entries given so far
	void *dir;
	char path[SP_PATH_MAX];
} handle_t;

struct sftp {
	const sftp_fs_t *fs;
	char home[SP_PATH_MAX];
	int inited;
	int broken;
	handle_t h[SFTP_HANDLES];
	uint8_t hdr[4];
	size_t hdr_have;
	uint8_t *body;
	size_t body_len, body_have;
	uint8_t *out;
	size_t out_len, out_off, out_cap;
};

// ---- reading a request ----

typedef struct { const uint8_t *p; size_t n; int err; } rd_t;

static uint32_t r32(rd_t *r)
{
	if (r->n < 4) { r->err = 1; r->n = 0; return 0; }
	uint32_t v = (uint32_t)r->p[0] << 24 | r->p[1] << 16 | r->p[2] << 8 | r->p[3];
	r->p += 4; r->n -= 4;
	return v;
}

static uint64_t r64(rd_t *r)
{
	uint64_t hi = r32(r);
	return hi << 32 | r32(r);
}

// A length-prefixed string: points into the request.
static const uint8_t *rstr(rd_t *r, size_t *len)
{
	uint32_t n = r32(r);
	if (r->err || n > r->n) { r->err = 1; r->n = 0; *len = 0; return NULL; }
	const uint8_t *s = r->p;
	r->p += n; r->n -= n;
	*len = n;
	return s;
}

// The attribute block: the values are not used (FAT has no owners, modes or settable times).
static void rattrs(rd_t *r)
{
	uint32_t f = r32(r);
	if (f & A_SIZE) r64(r);
	if (f & A_UIDGID) { r32(r); r32(r); }
	if (f & A_PERM) r32(r);
	if (f & A_TIME) { r32(r); r32(r); }
	if (f & A_EXT) {
		uint32_t c = r32(r);
		size_t l;
		for (uint32_t i = 0; i < c && !r->err; i++) { rstr(r, &l); rstr(r, &l); }
	}
}

// ---- writing an answer ----

static int reserve(sftp_t *s, size_t extra)
{
	if (s->out_len + extra <= s->out_cap)
		return 1;
	size_t cap = s->out_cap ? s->out_cap : 1024;
	while (cap < s->out_len + extra)
		cap *= 2;
	uint8_t *p = realloc(s->out, cap);
	if (p == NULL) { s->broken = 1; return 0; }
	s->out = p;
	s->out_cap = cap;
	return 1;
}

static void p8(sftp_t *s, uint8_t v)
{
	if (reserve(s, 1)) s->out[s->out_len++] = v;
}

static void p32(sftp_t *s, uint32_t v)
{
	if (!reserve(s, 4)) return;
	uint8_t *o = s->out + s->out_len;
	o[0] = v >> 24; o[1] = v >> 16; o[2] = v >> 8; o[3] = v;
	s->out_len += 4;
}

static void p64(sftp_t *s, uint64_t v)
{
	p32(s, v >> 32);
	p32(s, (uint32_t)v);
}

static void pstr(sftp_t *s, const void *d, size_t n)
{
	p32(s, n);
	if (reserve(s, n)) {
		memcpy(s->out + s->out_len, d, n);
		s->out_len += n;
	}
}

// An answer is "length, type, ..."; the length is patched at the end.
static size_t begin(sftp_t *s, uint8_t type)
{
	size_t start = s->out_len;
	p32(s, 0);
	p8(s, type);
	return start;
}

static void patch32(sftp_t *s, size_t at, uint32_t v)
{
	if (s->broken) return;
	s->out[at] = v >> 24; s->out[at + 1] = v >> 16; s->out[at + 2] = v >> 8; s->out[at + 3] = v;
}

static void end(sftp_t *s, size_t start)
{
	patch32(s, start, (uint32_t)(s->out_len - start - 4));
}

static void status(sftp_t *s, uint32_t id, uint32_t code, const char *msg)
{
	size_t b = begin(s, T_STATUS);
	p32(s, id);
	p32(s, code);
	pstr(s, msg, strlen(msg));
	pstr(s, "", 0);
	end(s, b);
}

static void ok(sftp_t *s, uint32_t id) { status(s, id, S_OK, "OK"); }

static void status_errno(sftp_t *s, uint32_t id, int e)
{
	switch (e) {
	case ENOENT: status(s, id, S_NO_SUCH_FILE, "No such file"); break;
	case EACCES: case EPERM: case EROFS: status(s, id, S_DENIED, strerror(e)); break;
	default: status(s, id, S_FAILURE, strerror(e)); break;
	}
}

// ---- attributes and names ----

static void put_attrs(sftp_t *s, const char *canon, const struct stat *st)
{
	int dir = S_ISDIR(st->st_mode);
	uint32_t perm = dir ? 0755 : 0644;
	if (!sp_writable(canon, NULL))
		perm &= ~0222u;
	p32(s, A_SIZE | A_PERM | A_TIME);
	p64(s, dir ? 0 : (uint64_t)st->st_size);
	p32(s, perm | (dir ? 0040000 : 0100000));
	p32(s, (uint32_t)st->st_mtime);
	p32(s, (uint32_t)st->st_mtime);
}

static void synth_dir(struct stat *st)
{
	memset(st, 0, sizeof *st);
	st->st_mode = S_IFDIR | 0755;
}

// stat of a canonical path; `/` is made up.
static int stat_path(sftp_t *s, const char *canon, struct stat *st)
{
	if (strcmp(canon, "/") == 0) {
		synth_dir(st);
		return 0;
	}
	return s->fs->stat(s->fs->ctx, canon, st);
}

static void put_name(sftp_t *s, const char *name, const char *canon, const struct stat *st)
{
	int dir = S_ISDIR(st->st_mode);
	unsigned perm = dir ? 0755 : 0644;
	if (!sp_writable(canon, NULL))
		perm &= ~0222u;
	char mode[11] = "----------";
	if (dir) mode[0] = 'd';
	static const char rwx[] = "rwxrwxrwx";
	for (int i = 0; i < 9; i++)
		if (perm & (0400u >> i))
			mode[1 + i] = rwx[i];
	time_t t = st->st_mtime;
	struct tm tm;
	char date[32] = "Jan  1 00:00";
	if (localtime_r(&t, &tm))
		strftime(date, sizeof date, "%b %e %H:%M", &tm);
	char line[SP_PATH_MAX + 80];
	snprintf(line, sizeof line, "%s   1 ace ace %8lld %s %s", mode, (long long)(dir ? 0 : st->st_size), date, name);
	pstr(s, name, strlen(name));
	pstr(s, line, strlen(line));
	put_attrs(s, canon, st);
}

// ---- handles ----

static handle_t *new_handle(sftp_t *s, uint32_t id, int kind, const char *path, uint32_t *idx)
{
	for (int i = 0; i < SFTP_HANDLES; i++) {
		if (s->h[i].kind == H_FREE) {
			memset(&s->h[i], 0, sizeof s->h[i]);
			s->h[i].kind = kind;
			s->h[i].fd = -1;
			strcpy(s->h[i].path, path);
			*idx = i;
			return &s->h[i];
		}
	}
	status(s, id, S_FAILURE, "too many open handles");
	return NULL;
}

static void send_handle(sftp_t *s, uint32_t id, uint32_t idx)
{
	size_t b = begin(s, T_HANDLE);
	p32(s, id);
	p32(s, 4);
	p32(s, idx);
	end(s, b);
}

static handle_t *find_handle(sftp_t *s, rd_t *r, uint32_t id)
{
	size_t l;
	const uint8_t *d = rstr(r, &l);
	if (r->err) { status(s, id, S_BAD_MESSAGE, "short request"); return NULL; }
	uint32_t idx = l == 4 ? (uint32_t)d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3] : SFTP_HANDLES;
	if (idx >= SFTP_HANDLES || s->h[idx].kind == H_FREE) {
		status(s, id, S_FAILURE, "bad handle");
		return NULL;
	}
	return &s->h[idx];
}

static void release(sftp_t *s, handle_t *h)
{
	if (h->kind == H_FILE && h->fd >= 0)
		s->fs->close(s->fs->ctx, h->fd);
	else if (h->kind == H_DIR && h->dir)
		s->fs->closedir(s->fs->ctx, h->dir);
	h->kind = H_FREE;
}

// ---- requests ----

// The canonical path of the next string of the request; on failure it has answered.
static int rpath(sftp_t *s, rd_t *r, uint32_t id, char *canon)
{
	size_t l;
	const uint8_t *p = rstr(r, &l);
	if (r->err) { status(s, id, S_BAD_MESSAGE, "short request"); return -1; }
	if (sp_canon(s->home, (const char *)p, l, canon, SP_PATH_MAX) != 0) {
		status(s, id, S_FAILURE, "path too long");
		return -1;
	}
	return 0;
}

// 1 when `canon` may be changed; else answers PERMISSION_DENIED.
static int check_writable(sftp_t *s, uint32_t id, const char *canon)
{
	const char *why;
	if (sp_writable(canon, &why))
		return 1;
	status(s, id, S_DENIED, why);
	return 0;
}

static void do_open(sftp_t *s, rd_t *r, uint32_t id)
{
	char canon[SP_PATH_MAX];
	if (rpath(s, r, id, canon)) return;
	uint32_t pf = r32(r);
	rattrs(r);
	if (r->err) { status(s, id, S_BAD_MESSAGE, "short request"); return; }
	int writing = pf & (PF_WRITE | PF_APPEND | PF_CREAT | PF_TRUNC);
	if (writing && !check_writable(s, id, canon)) return;
	if (strcmp(canon, "/") == 0) { status_errno(s, id, EISDIR); return; }
	int fl = (pf & PF_WRITE) ? ((pf & PF_READ) ? O_RDWR : O_WRONLY) : O_RDONLY;
	if (pf & PF_APPEND) fl |= O_APPEND;
	if (pf & PF_CREAT) fl |= O_CREAT;
	if (pf & PF_TRUNC) fl |= O_TRUNC;
	if (pf & PF_EXCL) fl |= O_EXCL;
	uint32_t idx;
	handle_t *h = new_handle(s, id, H_FILE, canon, &idx);
	if (!h) return;
	h->fd = s->fs->open(s->fs->ctx, canon, fl, 0644);
	if (h->fd < 0) {
		int e = errno;
		h->kind = H_FREE;
		status_errno(s, id, e);
		return;
	}
	h->append = (pf & PF_APPEND) != 0;
	send_handle(s, id, idx);
}

static void do_opendir(sftp_t *s, rd_t *r, uint32_t id)
{
	char canon[SP_PATH_MAX];
	if (rpath(s, r, id, canon)) return;
	uint32_t idx;
	if (strcmp(canon, "/") == 0) {
		handle_t *h = new_handle(s, id, H_ROOT, canon, &idx);
		if (h) send_handle(s, id, idx);
		return;
	}
	struct stat st;
	if (s->fs->stat(s->fs->ctx, canon, &st) != 0) { status_errno(s, id, errno); return; }
	if (!S_ISDIR(st.st_mode)) { status_errno(s, id, ENOTDIR); return; }
	handle_t *h = new_handle(s, id, H_DIR, canon, &idx);
	if (!h) return;
	h->dir = s->fs->opendir(s->fs->ctx, canon);
	if (h->dir == NULL) {
		int e = errno;
		h->kind = H_FREE;
		status_errno(s, id, e);
		return;
	}
	send_handle(s, id, idx);
}

static void do_read(sftp_t *s, rd_t *r, uint32_t id)
{
	handle_t *h = find_handle(s, r, id);
	if (!h) return;
	uint64_t off = r64(r);
	uint32_t len = r32(r);
	if (r->err) { status(s, id, S_BAD_MESSAGE, "short request"); return; }
	if (h->kind != H_FILE) { status(s, id, S_FAILURE, "not a file"); return; }
	if (len > SFTP_MAX_READ) len = SFTP_MAX_READ;
	if (s->fs->lseek(s->fs->ctx, h->fd, (off_t)off, SEEK_SET) < 0) { status_errno(s, id, errno); return; }
	const size_t hdr = 4 + 1 + 4 + 4;
	size_t base = s->out_len;
	if (!reserve(s, hdr + len)) return;
	ssize_t n = s->fs->read(s->fs->ctx, h->fd, s->out + base + hdr, len);
	if (n < 0) { status_errno(s, id, errno); return; }
	if (n == 0) { status(s, id, S_EOF, "EOF"); return; }
	size_t b = begin(s, T_DATA);
	p32(s, id);
	p32(s, (uint32_t)n);
	s->out_len += n;            // the data is already there
	end(s, b);
}

static void do_write(sftp_t *s, rd_t *r, uint32_t id)
{
	handle_t *h = find_handle(s, r, id);
	if (!h) return;
	uint64_t off = r64(r);
	size_t len;
	const uint8_t *d = rstr(r, &len);
	if (r->err) { status(s, id, S_BAD_MESSAGE, "short request"); return; }
	if (h->kind != H_FILE) { status(s, id, S_FAILURE, "not a file"); return; }
	if (!h->append && s->fs->lseek(s->fs->ctx, h->fd, (off_t)off, SEEK_SET) < 0) { status_errno(s, id, errno); return; }
	while (len > 0) {
		ssize_t n = s->fs->write(s->fs->ctx, h->fd, d, len);
		if (n <= 0) { status_errno(s, id, n < 0 ? errno : ENOSPC); return; }
		d += n; len -= n;
	}
	ok(s, id);
}

static void do_readdir(sftp_t *s, rd_t *r, uint32_t id)
{
	handle_t *h = find_handle(s, r, id);
	if (!h) return;
	if (h->kind != H_DIR && h->kind != H_ROOT) { status(s, id, S_FAILURE, "not a folder"); return; }
	size_t b = begin(s, T_NAME);
	size_t count_at = s->out_len;
	p32(s, id);
	p32(s, 0);
	uint32_t count = 0;
	while (count < DIR_BATCH) {
		const char *name;
		if (h->kind == H_ROOT) {
			if (h->pos >= 2) break;
			name = h->pos++ == 0 ? "sd" : "sys";
		} else {
			name = s->fs->readdir(s->fs->ctx, h->dir);
			if (name == NULL) break;
			if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
		}
		char canon[SP_PATH_MAX];
		struct stat st;
		if (sp_join(h->path, name, canon, sizeof canon) != 0) continue;
		if (s->fs->stat(s->fs->ctx, canon, &st) != 0) {
			if (h->kind != H_ROOT) continue;
			synth_dir(&st);
		}
		put_name(s, name, canon, &st);
		count++;
	}
	if (count == 0) {
		s->out_len = b;           // drop the empty NAME
		status(s, id, S_EOF, "EOF");
		return;
	}
	patch32(s, count_at + 4, count);
	end(s, b);
}

static void do_stat(sftp_t *s, rd_t *r, uint32_t id, int by_handle)
{
	char canon[SP_PATH_MAX];
	if (by_handle) {
		handle_t *h = find_handle(s, r, id);
		if (!h) return;
		strcpy(canon, h->path);
	} else if (rpath(s, r, id, canon)) {
		return;
	}
	struct stat st;
	if (stat_path(s, canon, &st) != 0) { status_errno(s, id, errno); return; }
	size_t b = begin(s, T_ATTRS);
	p32(s, id);
	put_attrs(s, canon, &st);
	end(s, b);
}

// REMOVE, RMDIR, MKDIR: kind 0, 1, 2.
static void do_change(sftp_t *s, rd_t *r, uint32_t id, int kind)
{
	char canon[SP_PATH_MAX];
	if (rpath(s, r, id, canon)) return;
	if (kind == 2) rattrs(r);
	if (r->err) { status(s, id, S_BAD_MESSAGE, "short request"); return; }
	if (!check_writable(s, id, canon)) return;
	if (kind != 2 && sp_is_mount(canon)) { status(s, id, S_DENIED, "mount points can't be removed"); return; }
	int rc = kind == 0 ? s->fs->unlink(s->fs->ctx, canon)
	       : kind == 1 ? s->fs->rmdir(s->fs->ctx, canon) : s->fs->mkdir(s->fs->ctx, canon);
	if (rc != 0) { status_errno(s, id, errno); return; }
	fprintf(stderr, "sftp: %s %s\n", kind == 0 ? "remove" : kind == 1 ? "rmdir" : "mkdir", canon);
	ok(s, id);
}

static void do_rename(sftp_t *s, rd_t *r, uint32_t id, int posix)
{
	char from[SP_PATH_MAX], to[SP_PATH_MAX];
	if (rpath(s, r, id, from) || rpath(s, r, id, to)) return;
	if (!check_writable(s, id, from) || !check_writable(s, id, to)) return;
	if (sp_is_mount(from)) { status(s, id, S_DENIED, "mount points can't be renamed"); return; }
	struct stat st;
	if (strcmp(from, to) != 0 && s->fs->stat(s->fs->ctx, to, &st) == 0) {
		if (!posix) { status(s, id, S_FAILURE, "target exists"); return; }
		if (!S_ISDIR(st.st_mode) && s->fs->unlink(s->fs->ctx, to) != 0) { status_errno(s, id, errno); return; }
	}
	if (s->fs->rename(s->fs->ctx, from, to) != 0) { status_errno(s, id, errno); return; }
	fprintf(stderr, "sftp: rename %s %s\n", from, to);
	ok(s, id);
}

static void do_realpath(sftp_t *s, rd_t *r, uint32_t id)
{
	char canon[SP_PATH_MAX];
	if (rpath(s, r, id, canon)) return;
	size_t b = begin(s, T_NAME);
	p32(s, id);
	p32(s, 1);
	pstr(s, canon, strlen(canon));
	pstr(s, canon, strlen(canon));
	p32(s, 0);                  // no attributes
	end(s, b);
}

static void do_extended(sftp_t *s, rd_t *r, uint32_t id)
{
	size_t l;
	const uint8_t *name = rstr(r, &l);
	if (r->err) { status(s, id, S_BAD_MESSAGE, "short request"); return; }
	if (l == strlen(POSIX_RENAME) && memcmp(name, POSIX_RENAME, l) == 0)
		do_rename(s, r, id, 1);
	else
		status(s, id, S_UNSUPPORTED, "unsupported request");
}

static void handle_packet(sftp_t *s, const uint8_t *body, size_t n)
{
	rd_t r = { body + 1, n - 1, 0 };
	uint8_t type = body[0];
	if (type == T_INIT) {
		if (s->inited) { s->broken = 1; return; }
		s->inited = 1;
		size_t b = begin(s, T_VERSION);
		p32(s, 3);
		pstr(s, POSIX_RENAME, strlen(POSIX_RENAME));
		pstr(s, "1", 1);
		end(s, b);
		return;
	}
	if (!s->inited) { s->broken = 1; return; }
	uint32_t id = r32(&r);
	if (r.err) { s->broken = 1; return; }
	switch (type) {
	case T_OPEN:     do_open(s, &r, id); break;
	case T_CLOSE: {
		handle_t *h = find_handle(s, &r, id);
		if (h) { release(s, h); ok(s, id); }
		break;
	}
	case T_READ:     do_read(s, &r, id); break;
	case T_WRITE:    do_write(s, &r, id); break;
	case T_LSTAT: case T_STAT: do_stat(s, &r, id, 0); break;
	case T_FSTAT:    do_stat(s, &r, id, 1); break;
	case T_SETSTAT: {
		char canon[SP_PATH_MAX];
		if (rpath(s, &r, id, canon)) break;
		rattrs(&r);
		if (r.err) status(s, id, S_BAD_MESSAGE, "short request"); else ok(s, id);
		break;
	}
	case T_FSETSTAT: {
		handle_t *h = find_handle(s, &r, id);
		if (!h) break;
		rattrs(&r);
		if (r.err) status(s, id, S_BAD_MESSAGE, "short request"); else ok(s, id);
		break;
	}
	case T_OPENDIR:  do_opendir(s, &r, id); break;
	case T_READDIR:  do_readdir(s, &r, id); break;
	case T_REMOVE:   do_change(s, &r, id, 0); break;
	case T_RMDIR:    do_change(s, &r, id, 1); break;
	case T_MKDIR:    do_change(s, &r, id, 2); break;
	case T_REALPATH: do_realpath(s, &r, id); break;
	case T_RENAME:   do_rename(s, &r, id, 0); break;
	case T_EXTENDED: do_extended(s, &r, id); break;
	default:         status(s, id, S_UNSUPPORTED, "unsupported request"); break;
	}
}

// ---- the session ----

sftp_t *sftp_new(const sftp_fs_t *fs, const char *home)
{
	if (home == NULL || home[0] != '/' || strlen(home) >= SP_PATH_MAX)
		return NULL;
	sftp_t *s = calloc(1, sizeof *s);
	if (s == NULL)
		return NULL;
	s->fs = fs;
	strcpy(s->home, home);
	return s;
}

void sftp_free(sftp_t *s)
{
	if (s == NULL)
		return;
	for (int i = 0; i < SFTP_HANDLES; i++)
		if (s->h[i].kind != H_FREE)
			release(s, &s->h[i]);
	free(s->body);
	free(s->out);
	free(s);
}

ssize_t sftp_feed(sftp_t *s, const uint8_t *data, size_t n)
{
	size_t used = 0;
	while (used < n && !s->broken) {
		if (s->body == NULL) {
			// Back-pressure only between requests, so a half-read one is never stuck.
			if (s->hdr_have == 0 && s->out_len - s->out_off >= SFTP_OUT_MAX)
				break;
			s->hdr[s->hdr_have++] = data[used++];
			if (s->hdr_have < 4)
				continue;
			uint32_t len = (uint32_t)s->hdr[0] << 24 | s->hdr[1] << 16 | s->hdr[2] << 8 | s->hdr[3];
			s->hdr_have = 0;
			if (len == 0 || len > SFTP_MAX_PACKET)
				return -1;
			s->body = malloc(len);
			if (s->body == NULL)
				return -1;
			s->body_len = len;
			s->body_have = 0;
		} else {
			size_t take = s->body_len - s->body_have;
			if (take > n - used)
				take = n - used;
			memcpy(s->body + s->body_have, data + used, take);
			s->body_have += take;
			used += take;
			if (s->body_have == s->body_len) {
				handle_packet(s, s->body, s->body_len);
				free(s->body);
				s->body = NULL;
			}
		}
	}
	return s->broken ? -1 : (ssize_t)used;
}

size_t sftp_output(sftp_t *s, const uint8_t **p)
{
	*p = s->out + s->out_off;
	return s->out_len - s->out_off;
}

void sftp_output_done(sftp_t *s, size_t n)
{
	s->out_off += n;
	if (s->out_off >= s->out_len) {
		s->out_off = s->out_len = 0;
		if (s->out_cap > 4 * SFTP_OUT_MAX) {      // a big burst: give the memory back
			free(s->out);
			s->out = NULL;
			s->out_cap = 0;
		}
	} else if (s->out_off >= SFTP_OUT_MAX) {
		memmove(s->out, s->out + s->out_off, s->out_len - s->out_off);
		s->out_len -= s->out_off;
		s->out_off = 0;
	}
}
