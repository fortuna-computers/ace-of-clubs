# git

The Git version control client: repositories on the SD card, remotes over
HTTPS, `http://`, `git://` or a local path. Built from libgit2 and its `lg2`
example front-end (see [libgit2](../../../developer/libgit2.md)).

## Synopsis

```
git [--git-dir DIR] COMMAND [ARGS...]
```

## Description

`git` with no command lists the commands. They work like real git's, with
fewer options:

| Command | Options and notes |
|---|---|
| `init [--bare] DIR` | also `-q`, `--initial-commit` |
| `clone [--bare] [--depth N] URL DIR` | |
| `add [-A] [-u] [-v] [-n] FILES...` | `-A`: new, changed and deleted files |
| `status [-s] [--porcelain] [-b]` | short format: git's two-letter codes |
| `commit -m MESSAGE` | only `-m` |
| `log` | `-n N`, `--oneline`, `-p`, `--author`, `--grep` ... |
| `diff` | `--cached`, `--stat`, `--name-only` ... |
| `fetch [REMOTE]` | default `origin` |
| `pull [REMOTE [BRANCH]]` | see below |
| `push [REMOTE [BRANCH]]` | the current branch, to the same name |
| `remote` | `add`, `remove`, `rename`, `set-url`, `show [-v]` |
| `ls-remote REMOTE` | a URL works outside a repository |
| `checkout`, `merge`, `tag`, `stash` | as `lg2` has them |
| `config KEY [VALUE]` | reads or sets one key of the repository |
| `blame`, `cat-file`, `describe` | |
| `for-each-ref`, `rev-list`, `rev-parse` | |
| `ls-files`, `show-index`, `index-pack` | |

Commands that real git has and these don't (`rm`, `mv`, `reset`, `branch`,
`rebase`, `show` ...) are missing. The ones listed were each run once on the
board, except `show-index` and `index-pack`; `init`, `add`, `status`,
`commit`, `log`, `diff`, `ls-files`, `clone`, `push` and `pull` are checked
by the test battery.

### Pull

`git pull` fetches the current branch's upstream (`branch.NAME.remote` and
`branch.NAME.merge`, set by `clone`; else `origin` and the same branch name)
and merges it:
- already up to date: nothing changes;
- a fast-forward: the branch moves and the files are checked out;
- otherwise a merge commit, "Merge branch 'X' of URL".

A local change that the merge would overwrite stops it before anything
changes. When both sides changed the same lines, `pull` writes conflict
markers (`<<<<<<<`, `>>>>>>>`) into the files, prints `CONFLICT: FILE` for
each and exits 1. `git status` then shows `UU FILE`. Fix the files, then
`git add` them and `git commit -m MESSAGE`: the commit becomes the merge
commit. Until then, `commit` refuses while conflicts are left, and `pull`
refuses to start.

### Credentials and identity

The name and email of commits come from `$HOME/.gitconfig` (`$HOME` is
`/sd/home`) or the repository's config:

```
[user]
  name = Ada Lovelace
  email = ada@example.com
```

For HTTPS remotes that need a login, `git` reads `$HOME/.git-credentials`,
in real git's "store" format, one URL per line:

```
https://USER:TOKEN@github.com
```

The first line whose scheme and host (and path, if the line has one) match
is used. With no match, `git` asks for the user and the password once (the
password is not shown) and does not save them. GitHub takes a personal
access token as the password, never the account password. `git` only reads
the file: write it with an editor. A user and password written in the remote's
URL itself are left out of the messages `git` prints and of the merge commit
`pull` writes.

### Differences from real git

- No SSH remotes (`git@host:...`, `ssh://`): use HTTPS.
- No hooks, no credential helpers, no pager, no editor: commit messages are
  given with `-m`.
- On FAT, `core.filemode` and `core.symlinks` are off: modes and links are
  not tracked.
- Prefer small repositories and shallow clones (`--depth 1`): each process
  has limited memory, and large packs are slow over Wi-Fi.
- The certificate of an HTTPS server is always checked; the clock must be
  set.

### Sizes and times

`git` is about 1.2 MB, loaded into PSRAM when it starts (0.6 s). On a
repository of one file, `add` takes about 0.7 s, `commit` 1 to 1.6 s,
`status`, `log` and `diff` 0.2 to 0.5 s. Over Wi-Fi from GitHub,
`clone --depth 1` of a repository of ten small files takes about 10 s and
1.4 MB of memory.

## Exit status

0 on success; 1 on an error, a rejected push, or a pull that left
conflicts.

## Examples

```sh
git clone --depth 1 https://github.com/octocat/Hello-World hw
cd hw
echo hi >> README
git add -A
git commit -m "Say hi"
git push
git pull
git status --porcelain
```
