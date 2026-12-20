// Host test for sshd's SFTP engine (task 14.12d): sftp.c on a temp folder, with the real POSIX
// calls behind the fs table. The temp folder holds `sd/` and `sys/`, so the tree the client sees
// (`/sd/x` -> <tmp>/sd/x) works as on the board; the engine itself makes `sys` read-only.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "sftp.h"
#include "sftp_path.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// ---- the fs table: POSIX under a temp root ----

static char root[128];

static const char *real(const char *path, char *buf, size_t cap)
{
	snprintf(buf, cap, "%s%s", root, path);
	return buf;
}

#define R(p) real(p, rb, sizeof rb)
static int f_open(void *c, const char *p, int fl, int m) { char rb[300]; (void)c; return open(R(p), fl, m); }
static int f_close(void *c, int fd) { (void)c; return close(fd); }
static off_t f_lseek(void *c, int fd, off_t o, int w) { (void)c; return lseek(fd, o, w); }
static ssize_t f_read(void *c, int fd, void *b, size_t n) { (void)c; return read(fd, b, n); }
static ssize_t f_write(void *c, int fd, const void *b, size_t n) { (void)c; return write(fd, b, n); }
static int f_stat(void *c, const char *p, struct stat *st) { char rb[300]; (void)c; return stat(R(p), st); }
static void *f_opendir(void *c, const char *p) { char rb[300]; (void)c; return opendir(R(p)); }
static const char *f_readdir(void *c, void *d) { struct dirent *e = readdir(d); (void)c; return e ? e->d_name : NULL; }
static int f_closedir(void *c, void *d) { (void)c; return closedir(d); }
static int f_unlink(void *c, const char *p) { char rb[300]; (void)c; return unlink(R(p)); }
static int f_mkdir(void *c, const char *p) { char rb[300]; (void)c; return mkdir(R(p), 0755); }
static int f_rmdir(void *c, const char *p) { char rb[300]; (void)c; return rmdir(R(p)); }
static int f_rename(void *c, const char *a, const char *b)
{
	char r1[300], r2[300];
	(void)c;
	return rename(real(a, r1, sizeof r1), real(b, r2, sizeof r2));
}

static const sftp_fs_t fs = { NULL, f_open, f_close, f_lseek, f_read, f_write, f_stat, f_opendir, f_readdir,
                              f_closedir, f_unlink, f_mkdir, f_rmdir, f_rename };

// ---- building requests and reading answers ----

typedef struct { uint8_t d[70000]; size_t n; } buf_t;

static void b8(buf_t *b, int v) { b->d[b->n++] = v; }
static void b32(buf_t *b, uint32_t v) { b8(b, v >> 24); b8(b, v >> 16); b8(b, v >> 8); b8(b, v); }
static void b64(buf_t *b, uint64_t v) { b32(b, v >> 32); b32(b, (uint32_t)v); }
static void bstr(buf_t *b, const void *s, size_t n) { b32(b, n); memcpy(b->d + b->n, s, n); b->n += n; }
static void bcs(buf_t *b, const char *s) { bstr(b, s, strlen(s)); }

// A request as the wire sees it: length, type, id, then the caller adds the fields.
static void begin(buf_t *b, int type, uint32_t id)
{
	b->n = 4;
	b8(b, type);
	if (type != 1)
		b32(b, id);
}

static void finish(buf_t *b)
{
	uint32_t len = b->n - 4;
	b->d[0] = len >> 24; b->d[1] = len >> 16; b->d[2] = len >> 8; b->d[3] = len;
}

static sftp_t *S;
static uint8_t ans[400000];
static size_t ans_n, ans_pos;

// Everything the engine has queued, moved into ans.
static void drain(void)
{
	const uint8_t *p;
	size_t n = sftp_output(S, &p);
	memcpy(ans + ans_n, p, n);
	ans_n += n;
	sftp_output_done(S, n);
}

static void send_raw(const uint8_t *d, size_t n, size_t chunk)
{
	ans_n = ans_pos = 0;
	for (size_t i = 0; i < n; i += chunk) {
		size_t c = n - i < chunk ? n - i : chunk;
		ssize_t k = sftp_feed(S, d + i, c);
		CHECK(k == (ssize_t)c);
	}
	drain();
}

static void send(buf_t *b)
{
	finish(b);
	send_raw(b->d, b->n, b->n);
}

// The next answer packet in ans: type, id and a cursor on its fields.
static int a_type;
static uint32_t a_id;
static const uint8_t *a_p;
static size_t a_left;

static int next_answer(void)
{
	if (ans_pos + 5 > ans_n)
		return 0;
	uint32_t len = (uint32_t)ans[ans_pos] << 24 | ans[ans_pos + 1] << 16 | ans[ans_pos + 2] << 8 | ans[ans_pos + 3];
	const uint8_t *p = ans + ans_pos + 4;
	ans_pos += 4 + len;
	a_type = p[0];
	a_p = p + 1; a_left = len - 1;
	a_id = 0;
	if (a_type != 2) {
		a_id = (uint32_t)a_p[0] << 24 | a_p[1] << 16 | a_p[2] << 8 | a_p[3];
		a_p += 4; a_left -= 4;
	}
	return 1;
}

static uint32_t a32(void)
{
	uint32_t v = (uint32_t)a_p[0] << 24 | a_p[1] << 16 | a_p[2] << 8 | a_p[3];
	a_p += 4; a_left -= 4;
	return v;
}

static uint64_t a64(void) { uint64_t h = a32(); return h << 32 | a32(); }

// A string: copied into out (NUL-terminated, cut to cap-1); returns its length.
static size_t astr(char *out, size_t cap)
{
	size_t n = a32();
	size_t c = n < cap - 1 ? n : cap - 1;
	memcpy(out, a_p, c);
	out[c] = '\0';
	a_p += n; a_left -= n;
	return n;
}

// Sends the request and checks the answer is a STATUS with this code.
static int expect_status(buf_t *b, uint32_t id, uint32_t code)
{
	send(b);
	return next_answer() && a_type == 101 && a_id == id && a32() == code;
}

static uint32_t expect_handle(buf_t *b, uint32_t id)
{
	send(b);
	if (!next_answer() || a_type != 102 || a_id != id || a32() != 4)
		return 0xffffffffu;
	return a32();
}

static void req_path(buf_t *b, int type, uint32_t id, const char *path)
{
	begin(b, type, id);
	bcs(b, path);
}

static void hreq(buf_t *b, int type, uint32_t id, uint32_t h)
{
	begin(b, type, id);
	b32(b, 4);
	b32(b, h);
}

static uint32_t open_file(buf_t *b, uint32_t id, const char *path, uint32_t pflags)
{
	begin(b, 3, id);
	bcs(b, path);
	b32(b, pflags);
	b32(b, 0);
	return expect_handle(b, id);
}

static int write_at(buf_t *b, uint32_t id, uint32_t h, uint64_t off, const void *d, size_t n)
{
	hreq(b, 6, id, h);
	b64(b, off);
	bstr(b, d, n);
	return expect_status(b, id, 0);
}

static void make_file(const char *path, const char *text)
{
	char rb[300];
	FILE *f = fopen(R(path), "w");
	fputs(text, f);
	fclose(f);
}

static int exists(const char *path)
{
	char rb[300];
	struct stat st;
	return stat(R(path), &st) == 0;
}

// ---- tests ----

static void test_paths(void)
{
	char o[64];
	CHECK(sp_canon("/sd/home", ".", 1, o, sizeof o) == 0 && strcmp(o, "/sd/home") == 0);
	CHECK(sp_canon("/sd/home", "", 0, o, sizeof o) == 0 && strcmp(o, "/sd/home") == 0);
	CHECK(sp_canon("/sd/home", "a/./b//c/", 9, o, sizeof o) == 0 && strcmp(o, "/sd/home/a/b/c") == 0);
	CHECK(sp_canon("/sd/home", "..", 2, o, sizeof o) == 0 && strcmp(o, "/sd") == 0);
	CHECK(sp_canon("/sd/home", "../../sys", 9, o, sizeof o) == 0 && strcmp(o, "/sys") == 0);
	CHECK(sp_canon("/sd/home", "../../../..", 11, o, sizeof o) == 0 && strcmp(o, "/") == 0);
	CHECK(sp_canon("/sd/home", "/sd/../sys", 10, o, sizeof o) == 0 && strcmp(o, "/sys") == 0);
	CHECK(sp_canon("/sd/home", "/", 1, o, sizeof o) == 0 && strcmp(o, "/") == 0);
	CHECK(sp_canon("/sd/home", "/x/", 3, o, sizeof o) == 0 && strcmp(o, "/x") == 0);
	CHECK(sp_canon("/sd/home", "abcdefghijklmnop", 16, o, 20) == -1);     // does not fit
	CHECK(sp_canon("sd/home", "a", 1, o, sizeof o) == -1);                 // home must be absolute
	const char *why = NULL;
	CHECK(sp_writable("/sd/a", &why) == 1);
	CHECK(sp_writable("/sys", &why) == 0 && strcmp(why, "/sys is read-only") == 0);
	CHECK(sp_writable("/sys/lib/x", NULL) == 0);
	CHECK(sp_writable("/sysx", NULL) == 0);                                // a new name in /
	CHECK(sp_writable("/sd", NULL) == 1);                                  // (mkdir fails: it exists)
	CHECK(sp_writable("/", &why) == 0 && strcmp(why, "/ is read-only") == 0);
	CHECK(sp_is_mount("/") && sp_is_mount("/sd") && sp_is_mount("/sys") && !sp_is_mount("/sd/a"));
	CHECK(sp_join("/", "sd", o, sizeof o) == 0 && strcmp(o, "/sd") == 0);
	CHECK(sp_join("/sd", "a", o, sizeof o) == 0 && strcmp(o, "/sd/a") == 0);
	CHECK(sp_join("/sd", "abcdefghij", o, 8) == -1);
}

static void test_init_and_realpath(buf_t *b)
{
	begin(b, 1, 0);
	b32(b, 3);
	send(b);
	CHECK(next_answer() && a_type == 2);
	CHECK(a32() == 3);
	char s[64];
	astr(s, sizeof s);
	CHECK(strcmp(s, "posix-rename@openssh.com") == 0);
	astr(s, sizeof s);
	CHECK(strcmp(s, "1") == 0);
	CHECK(a_left == 0);

	const char *in[] = { ".", "..", "/sd/../sys", "a/../b" };
	const char *want[] = { "/sd/home", "/sd", "/sys", "/sd/home/b" };
	for (int i = 0; i < 4; i++) {
		req_path(b, 16, 10 + i, in[i]);
		send(b);
		CHECK(next_answer() && a_type == 104 && a_id == 10u + i);
		CHECK(a32() == 1);
		astr(s, sizeof s);
		CHECK(strcmp(s, want[i]) == 0);
	}
}

static void test_file_io(buf_t *b)
{
	static uint8_t data[40000];
	for (size_t i = 0; i < sizeof data; i++)
		data[i] = (uint8_t)(i * 7);
	uint32_t h = open_file(b, 20, "/sd/home/f.bin", 0x2 | 0x8 | 0x10);   // WRITE|CREAT|TRUNC
	CHECK(h != 0xffffffffu);
	CHECK(write_at(b, 21, h, 0, data, 32768));
	CHECK(write_at(b, 22, h, 32768, data + 32768, sizeof data - 32768));
	CHECK(expect_status((hreq(b, 4, 23, h), b), 23, 0));

	req_path(b, 17, 24, "f.bin");
	send(b);
	CHECK(next_answer() && a_type == 105 && a_id == 24);
	uint32_t fl = a32();
	CHECK(fl & 1);
	CHECK(a64() == sizeof data);
	CHECK(fl & 4);
	CHECK((a32() & 0170000) == 0100000);

	h = open_file(b, 25, "/sd/home/f.bin", 1);
	CHECK(h != 0xffffffffu);
	static uint8_t back[40000];
	size_t got = 0;
	int chunks = 0;
	while (got < sizeof back) {
		hreq(b, 5, 30 + chunks, h);
		b64(b, got);
		b32(b, 16384);                    // three requests: 16384, 16384, 7232
		send(b);
		if (!next_answer() || a_type != 103 || a_id != 30u + chunks)
			break;
		size_t n = a32();
		memcpy(back + got, a_p, n);
		got += n;
		chunks++;
	}
	CHECK(chunks == 3 && got == sizeof data && memcmp(back, data, sizeof data) == 0);
	hreq(b, 5, 40, h);
	b64(b, sizeof data);
	b32(b, 100);
	CHECK(expect_status(b, 40, 1));        // EOF
	// a read above the cap is cut to 32 KB
	hreq(b, 5, 41, h);
	b64(b, 0);
	b32(b, 60000);
	send(b);
	CHECK(next_answer() && a_type == 103 && a32() == SFTP_MAX_READ);
	CHECK(expect_status((hreq(b, 4, 42, h), b), 42, 0));

	// a write past the end extends the file
	h = open_file(b, 43, "/sd/home/g.bin", 0x2 | 0x8);
	CHECK(write_at(b, 44, h, 100, "xy", 2));
	CHECK(expect_status((hreq(b, 4, 45, h), b), 45, 0));
	req_path(b, 17, 46, "/sd/home/g.bin");
	send(b);
	CHECK(next_answer() && a_type == 105);
	a32();
	CHECK(a64() == 102);

	// EXCL on an existing file fails; a missing file is NO_SUCH_FILE
	begin(b, 3, 47);
	bcs(b, "/sd/home/g.bin");
	b32(b, 0x2 | 0x8 | 0x20);
	b32(b, 0);
	CHECK(expect_status(b, 47, 4));
	begin(b, 3, 48);
	bcs(b, "/sd/home/none");
	b32(b, 1);
	b32(b, 0);
	CHECK(expect_status(b, 48, 2));
	req_path(b, 17, 49, "/sd/home/none");
	CHECK(expect_status(b, 49, 2));
}

static void test_dirs(buf_t *b)
{
	// the root lists sd and sys
	req_path(b, 11, 50, "/");
	uint32_t h = expect_handle(b, 50);
	hreq(b, 12, 51, h);
	send(b);
	CHECK(next_answer() && a_type == 104 && a_id == 51);
	CHECK(a32() == 2);
	char n1[64], n2[64], l[200];
	astr(n1, sizeof n1);
	astr(l, sizeof l);
	CHECK(strcmp(n1, "sd") == 0 && l[0] == 'd');
	CHECK(strncmp(l, "drwxr-xr-x", 10) == 0);
	a32(); a64(); a32(); a32(); a32();                    // attrs
	astr(n2, sizeof n2);
	astr(l, sizeof l);
	CHECK(strcmp(n2, "sys") == 0 && strncmp(l, "dr-xr-xr-x", 10) == 0);
	hreq(b, 12, 52, h);
	CHECK(expect_status(b, 52, 1));
	CHECK(expect_status((hreq(b, 4, 53, h), b), 53, 0));

	// 70 files: batches of 32, 32, 6, then EOF
	char rb[300], p[300];
	mkdir(R("/sd/many"), 0755);
	for (int i = 0; i < 70; i++) {
		snprintf(p, sizeof p, "/sd/many/file%02d.txt", i);
		make_file(p, "12345");
	}
	req_path(b, 11, 54, "/sd/many");
	h = expect_handle(b, 54);
	int total = 0, batches = 0;
	for (;;) {
		hreq(b, 12, 55, h);
		send(b);
		if (!next_answer() || a_type != 104)
			break;
		uint32_t c = a32();
		batches++;
		total += c;
		for (uint32_t i = 0; i < c; i++) {
			astr(n1, sizeof n1);
			astr(l, sizeof l);
			// "-rw-r--r--   1 ace ace        5 <date> name"
			CHECK(strncmp(l, "-rw-r--r--   1 ace ace        5 ", 31) == 0);
			CHECK(strlen(l) > strlen(n1) && strcmp(l + strlen(l) - strlen(n1), n1) == 0);
			uint32_t fl = a32();
			CHECK(fl == 13);
			a64(); a32(); a32(); a32();
		}
	}
	CHECK(batches == 3 && total == 70);
	CHECK(a_type == 101 && a32() == 1);
	CHECK(expect_status((hreq(b, 4, 56, h), b), 56, 0));

	// OPENDIR on a file, and on nothing
	req_path(b, 11, 57, "/sd/home/f.bin");
	CHECK(expect_status(b, 57, 4));
	req_path(b, 11, 58, "/sd/nonesuch");
	CHECK(expect_status(b, 58, 2));
}

static void test_changes(buf_t *b)
{
	req_path(b, 14, 60, "/sd/home/dir");
	b32(b, 0);                             // MKDIR's attrs: none
	CHECK(expect_status(b, 60, 0));
	CHECK(exists("/sd/home/dir"));
	make_file("/sd/home/dir/in.txt", "x");
	req_path(b, 15, 61, "/sd/home/dir");
	CHECK(expect_status(b, 61, 4));        // not empty
	req_path(b, 13, 62, "/sd/home/dir/in.txt");
	CHECK(expect_status(b, 62, 0));
	CHECK(!exists("/sd/home/dir/in.txt"));
	req_path(b, 15, 63, "/sd/home/dir");
	CHECK(expect_status(b, 63, 0));
	CHECK(!exists("/sd/home/dir"));
	req_path(b, 13, 64, "/sd/home/dir");
	CHECK(expect_status(b, 64, 2));

	// RENAME fails when the target exists; the posix extension overwrites
	make_file("/sd/home/a.txt", "AAA");
	make_file("/sd/home/b.txt", "BBB");
	begin(b, 18, 65);
	bcs(b, "a.txt");
	bcs(b, "b.txt");
	CHECK(expect_status(b, 65, 4));
	CHECK(exists("/sd/home/a.txt"));
	begin(b, 18, 66);
	bcs(b, "a.txt");
	bcs(b, "c.txt");
	CHECK(expect_status(b, 66, 0));
	CHECK(!exists("/sd/home/a.txt") && exists("/sd/home/c.txt"));
	begin(b, 200, 67);
	bcs(b, "posix-rename@openssh.com");
	bcs(b, "c.txt");
	bcs(b, "b.txt");
	CHECK(expect_status(b, 67, 0));
	char rb[300], t[8] = "";
	FILE *f = fopen(R("/sd/home/b.txt"), "r");
	CHECK(f != NULL && fgets(t, sizeof t, f) && strcmp(t, "AAA") == 0);
	if (f) fclose(f);
	CHECK(!exists("/sd/home/c.txt"));

	// SETSTAT and FSETSTAT are accepted and ignored
	begin(b, 9, 68);
	bcs(b, "b.txt");
	b32(b, 1 | 4 | 8);
	b64(b, 0);
	b32(b, 0600);
	b32(b, 1);
	b32(b, 2);
	CHECK(expect_status(b, 68, 0));
}

static void test_readonly(buf_t *b)
{
	char rb[300];
	mkdir(R("/sys/lib"), 0755);
	make_file("/sys/lib/ro.txt", "ro");
	char s[128];
	// every change under /sys, and to /, is PERMISSION_DENIED with the reason
	req_path(b, 14, 70, "/sys/new");
	b32(b, 0);
	send(b);
	CHECK(next_answer() && a_type == 101 && a32() == 3);
	astr(s, sizeof s);
	CHECK(strcmp(s, "/sys is read-only") == 0);
	CHECK(!exists("/sys/new"));
	req_path(b, 13, 71, "/sys/lib/ro.txt");
	CHECK(expect_status(b, 71, 3));
	CHECK(exists("/sys/lib/ro.txt"));
	req_path(b, 15, 72, "/sys/lib");
	CHECK(expect_status(b, 72, 3));
	begin(b, 3, 73);
	bcs(b, "/sys/x");
	b32(b, 0x2 | 0x8);
	b32(b, 0);
	CHECK(expect_status(b, 73, 3));
	begin(b, 3, 74);
	bcs(b, "/sys/lib/ro.txt");
	b32(b, 0x2);
	b32(b, 0);
	CHECK(expect_status(b, 74, 3));
	begin(b, 18, 75);
	bcs(b, "/sd/home/b.txt");
	bcs(b, "/sys/b.txt");
	CHECK(expect_status(b, 75, 3));
	begin(b, 18, 76);
	bcs(b, "/sys/lib/ro.txt");
	bcs(b, "/sd/home/ro.txt");
	CHECK(expect_status(b, 76, 3));
	req_path(b, 14, 77, "/newtop");
	b32(b, 0);
	send(b);
	CHECK(next_answer() && a_type == 101 && a32() == 3);
	astr(s, sizeof s);
	CHECK(strcmp(s, "/ is read-only") == 0);
	// the mount points stay
	begin(b, 18, 78);
	bcs(b, "/sd");
	bcs(b, "/sd2");
	CHECK(expect_status(b, 78, 3));
	req_path(b, 15, 79, "/sd");
	CHECK(expect_status(b, 79, 3));
	// reading /sys is fine, and shows no write bits
	begin(b, 3, 80);
	bcs(b, "/sys/lib/ro.txt");
	b32(b, 1);
	b32(b, 0);
	uint32_t h = expect_handle(b, 80);
	CHECK(h != 0xffffffffu);
	hreq(b, 8, 81, h);
	send(b);
	CHECK(next_answer() && a_type == 105);
	a32(); a64();
	CHECK((a32() & 07777) == 0444);
	CHECK(expect_status((hreq(b, 4, 82, h), b), 82, 0));
}

static void test_handles(buf_t *b)
{
	uint32_t h[9];
	for (int i = 0; i < 8; i++) {
		h[i] = open_file(b, 90 + i, "/sd/home/b.txt", 1);
		CHECK(h[i] != 0xffffffffu);
	}
	begin(b, 3, 98);
	bcs(b, "/sd/home/b.txt");
	b32(b, 1);
	b32(b, 0);
	send(b);
	CHECK(next_answer() && a_type == 101 && a32() == 4);
	char s[64];
	astr(s, sizeof s);
	CHECK(strstr(s, "too many") != NULL);
	CHECK(expect_status((hreq(b, 4, 99, h[3]), b), 99, 0));
	CHECK(expect_status((hreq(b, 4, 100, h[3]), b), 100, 4));      // closed twice: bad handle
	h[8] = open_file(b, 101, "/sd/home/b.txt", 1);                 // the slot is free again
	CHECK(h[8] != 0xffffffffu);
	hreq(b, 4, 102, 77);
	CHECK(expect_status(b, 102, 4));
	for (int i = 0; i < 9; i++)
		if (i != 3)
			CHECK(expect_status((hreq(b, 4, 110 + i, h[i]), b), 110 + i, 0));
}

static void test_unsupported_and_bad(buf_t *b)
{
	req_path(b, 19, 120, "/sd/home/b.txt");                        // READLINK
	CHECK(expect_status(b, 120, 8));
	begin(b, 20, 121);                                              // SYMLINK
	bcs(b, "a");
	bcs(b, "b");
	CHECK(expect_status(b, 121, 8));
	begin(b, 200, 122);
	bcs(b, "statvfs@openssh.com");
	bcs(b, "/sd");
	CHECK(expect_status(b, 122, 8));
	begin(b, 77, 123);                                              // a type nobody knows
	CHECK(expect_status(b, 123, 8));
	begin(b, 13, 124);                                              // REMOVE with a cut string
	b32(b, 50);
	b8(b, 'x');
	CHECK(expect_status(b, 124, 5));
	req_path(b, 17, 125, "/sd/home/b.txt");                        // the session goes on
	send(b);
	CHECK(next_answer() && a_type == 105 && a_id == 125);
}

static void test_split_feeds(buf_t *b)
{
	// REALPATH and a status, sent a byte at a time
	req_path(b, 16, 130, "x/../y");
	finish(b);
	send_raw(b->d, b->n, 1);
	CHECK(next_answer() && a_type == 104 && a_id == 130);
	// two requests in one feed
	buf_t b2;
	req_path(b, 17, 131, "/sd/home/b.txt");
	finish(b);
	req_path(&b2, 17, 132, "/sd/home/none");
	finish(&b2);
	uint8_t both[200];
	memcpy(both, b->d, b->n);
	memcpy(both + b->n, b2.d, b2.n);
	send_raw(both, b->n + b2.n, b->n + b2.n);
	CHECK(next_answer() && a_type == 105 && a_id == 131);
	CHECK(next_answer() && a_type == 101 && a_id == 132);
}

static void test_back_pressure(buf_t *b)
{
	// 64 READs of 32 KB queued at once: the feed takes only part of them until the output drains
	uint32_t h = open_file(b, 140, "/sd/home/f.bin", 1);
	static uint8_t reqs[64 * 40];
	size_t n = 0;
	for (int i = 0; i < 64; i++) {
		hreq(b, 5, 200 + i, h);
		b64(b, 0);
		b32(b, 32768);
		finish(b);
		memcpy(reqs + n, b->d, b->n);
		n += b->n;
	}
	size_t fed = 0;
	ssize_t k = sftp_feed(S, reqs, n);
	CHECK(k > 0 && (size_t)k < n);        // stopped: more than SFTP_OUT_MAX waiting
	fed += k;
	const uint8_t *p;
	size_t waiting = sftp_output(S, &p);
	CHECK(waiting >= SFTP_OUT_MAX && waiting < SFTP_OUT_MAX + 2 * SFTP_MAX_READ);
	CHECK(sftp_feed(S, reqs + fed, n - fed) == 0);       // still full: takes nothing
	size_t answered = 0, rounds = 0;
	ans_n = 0;
	while (fed < n || sftp_output(S, &p) > 0) {
		size_t w = sftp_output(S, &p);
		if (w > 0) {
			memcpy(ans + ans_n, p, w);
			ans_n += w;
			sftp_output_done(S, w);
			if (ans_n > 200000) {              // count and clear, as a sender would
				ans_pos = 0;
				while (next_answer())
					answered++;
				ans_n = 0;
			}
		}
		k = sftp_feed(S, reqs + fed, n - fed);
		CHECK(k >= 0);
		fed += k;
		if (++rounds > 1000)
			break;
	}
	ans_pos = 0;
	while (next_answer())
		answered++;
	CHECK(fed == n && answered == 64);
	ans_n = ans_pos = 0;
	CHECK(expect_status((hreq(b, 4, 141, h), b), 141, 0));
}

static void test_broken_streams(void)
{
	// an oversized length ends the session
	sftp_t *t = sftp_new(&fs, "/sd/home");
	uint8_t big[4] = { 0, 0x04, 0, 1 };                 // 256 KB + 1
	CHECK(sftp_feed(t, big, 4) == -1);
	sftp_free(t);
	// a length of zero too
	t = sftp_new(&fs, "/sd/home");
	uint8_t zero[4] = { 0, 0, 0, 0 };
	CHECK(sftp_feed(t, zero, 4) == -1);
	sftp_free(t);
	// the largest legal length is taken
	t = sftp_new(&fs, "/sd/home");
	uint8_t top[4] = { 0, 0x04, 0, 0 };
	CHECK(sftp_feed(t, top, 4) == 4);
	sftp_free(t);
	// a request before INIT
	t = sftp_new(&fs, "/sd/home");
	uint8_t early[] = { 0, 0, 0, 9, 17, 0, 0, 0, 1, 0, 0, 0, 0 };
	CHECK(sftp_feed(t, early, sizeof early) == -1);
	sftp_free(t);
	// INIT twice
	t = sftp_new(&fs, "/sd/home");
	uint8_t init[] = { 0, 0, 0, 5, 1, 0, 0, 0, 3 };
	CHECK(sftp_feed(t, init, sizeof init) == (ssize_t)sizeof init);
	CHECK(sftp_feed(t, init, sizeof init) == -1);
	sftp_free(t);
	CHECK(sftp_new(&fs, "relative") == NULL);
}

int main(void)
{
	snprintf(root, sizeof root, "/tmp/test_sftp_XXXXXX");
	if (mkdtemp(root) == NULL) {
		perror("mkdtemp");
		return 1;
	}
	char cmd[300], rb[300];
	mkdir(R("/sd"), 0755);
	mkdir(R("/sys"), 0755);
	mkdir(R("/sd/home"), 0755);

	test_paths();
	S = sftp_new(&fs, "/sd/home");
	static buf_t b;
	test_init_and_realpath(&b);
	test_file_io(&b);
	test_dirs(&b);
	test_changes(&b);
	test_readonly(&b);
	test_handles(&b);
	test_unsupported_and_bad(&b);
	test_split_feeds(&b);
	test_back_pressure(&b);
	// leave a handle open: sftp_free closes it
	open_file(&b, 150, "/sd/home/b.txt", 1);
	sftp_free(S);
	test_broken_streams();

	snprintf(cmd, sizeof cmd, "rm -rf %s", root);
	if (system(cmd) != 0)
		printf("could not remove %s\n", root);
	printf("test_sftp: %d passed, %d failed\n", passed, failed);
	return failed != 0;
}
