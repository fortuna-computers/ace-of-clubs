// ide_util.h -- the IDE window's pure helpers (no widgets): tree order, tab
// names, text repair. Host-tested in test/test_ide.c.
#ifndef IDE_UTIL_H
#define IDE_UTIL_H
#include <stdbool.h>
#include <stddef.h>

#define IDE_PATH_MAX 256          // bytes, NUL included, as the file dialog
#define IDE_MAIN "main.lua"       // what Run runs: the project folder's file of this name,
#define IDE_MAIN_TL "main.tl"     // tried first: Play builds the project's .tl files and runs the Lua
#define IDE_TL_BUILD "/sys/lualib/tl_build.lua"   // run by lua with the project as current folder (5.4k)
#define IDE_COMPILED ".compiled"  // where it writes X.lua for X.tl
#define IDE_RAM_BUILD "/tmp/ide"  // Play's build folder on the RAM drive (14.25c), plus the project root

// One folder entry as the tree shows it.
typedef struct {
    char *name;
    bool dir;
} ide_entry;

// Whether the tree shows a name: not "", not starting with '.' (dot-files, "." and "..").
bool ide_tree_shown(const char *name);
// Folders first, then files; each group by name, ignoring ASCII case (ties by bytes).
void ide_tree_sort(ide_entry *e, size_t n);

// The tab text for paths[i] among the n open paths: its file name, or "name - parent/"
// when another open path has the same file name (parent: the folder's own name; "" for
// a file at the root, which gives "name - /").
void ide_tab_name(const char *const *paths, int n, int i, char *out, size_t size);

// A copy of len bytes as valid UTF-8, NUL-ended: each NUL or byte that doesn't start a
// valid sequence becomes U+FFFD, counted in *bad. NULL when out of memory.
char *ide_text_fix(const char *s, size_t len, size_t *bad);

// The file Play runs: main.tl when the project has it, else main.lua, else NULL.
const char *ide_main_pick(bool has_tl, bool has_lua);

// The folder Play builds Teal into: IDE_RAM_BUILD + root ("/sd/p" -> "/tmp/ide/sd/p") when
// has_ram and it fits in size, else IDE_COMPILED (relative to the project). Returns 1 for
// the RAM folder, 0 for IDE_COMPILED.
int ide_play_dir(const char *root, bool has_ram, char *out, size_t size);

// path, as an error message names it, when it is a .lua under build_dir (absolute, the folder
// of the last Play; NULL: none) or under IDE_COMPILED (relative to the project, "./" allowed):
// its Teal source in out ("lib/x.tl"), 1. 0 when it is not (elsewhere, not .lua; the prefix must
// end at a '/') or out is too small.
int ide_compiled_source(const char *path, const char *build_dir, char *out, size_t size);

// A new project's name: 1-63 bytes, not "." or "..", no '/' or control character.
bool ide_name_ok(const char *name);

// A Markdown link as the absolute path it names, relative to the file `from` (absolute):
// "#anchor" and "?query" dropped, "." and ".." folded. 0, or -1 when it is not a local
// .md / .markdown file (empty, a "scheme:" link, another extension) or doesn't fit.
int ide_md_link_path(const char *from, const char *link, char *out, size_t size);

// One line of `git status --porcelain` (no newline): the path when its two-letter code is a
// conflict (UU, AA, DU, UD), else NULL. The path is the rest of the line after
// "XY "; it points into line.
const char *ide_porcelain_conflict(const char *line);

// One folder's entries, for ide_tl_files: rel is "" (the project folder) or "a/b" (no
// trailing '/'). Sets *e to n entries, the array and each name malloc'd (ide_tl_files frees
// them). 0, or -1 and errno.
typedef int (*ide_dir_reader)(const char *rel, ide_entry **e, size_t *n, void *user);
// The project's Teal files, as paths relative to its folder, sorted by bytes: every "*.tl"
// in the folders the tree shows (ide_tree_shown: dot-files and dot-folders skipped), "*.d.tl"
// only when decls. Folders 16 deep and paths that don't fit IDE_PATH_MAX are left out.
// *out: n malloc'd paths (ide_tl_files_free). n, or -1 and errno (a read failed, ENOMEM).
int ide_tl_files(ide_dir_reader read, void *user, bool decls, char ***out);
void ide_tl_files_free(char **v, int n);

#endif
