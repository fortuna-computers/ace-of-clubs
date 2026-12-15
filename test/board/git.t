# git (task 14.24, programs/sh/git/: libgit2's lg2 with our pull): offline, in
# the scratch directory. a is the first repository, bare.git its bare clone,
# b and c two clones of that which push to it and pull from it. Local remotes
# never ask for credentials; HTTPS clone, push with a token and the prompt are
# checked by hand (COVERAGE "Checks by hand").
% timeout 60

# --- init, add, status, commit, log, diff
$ git init a
~ Initialized empty Git repository in .*/a/
$ cd a; git config user.name "Ace Test"; git config user.email ace@example.com
$ echo one > f; git add f; git status --porcelain
A  f
$ git commit -m first > /dev/null; echo $?
0
$ git log --oneline | wc -l
~ \s*1
$ git log -n 1 | grep Author
Author: Ace Test <ace@example.com>
$ echo two >> f; echo new > g; git status --porcelain
 M f
?? g
$ git diff | grep '^[-+][a-z]'
+two
$ git add -A; git status --porcelain
M  f
A  g
$ git commit -m second > /dev/null; git status --porcelain; echo $?
0
$ git ls-files
f
g
$ git commit
~ usage: git commit .*
? 1

# --- a bare clone, and two clones of it
$ cd ..; git clone --bare /sd/tmp/bt/a bare.git > /dev/null; echo $?
0
$ git clone /sd/tmp/bt/bare.git b > /dev/null; echo $?; cat b/f
0
one
two
$ git clone /sd/tmp/bt/bare.git c > /dev/null; echo $?
0
$ cd b; git config user.name "B"; git config user.email b@example.com; cd ../c; git config user.name "C"; git config user.email c@example.com

# --- c commits and pushes; b pulls it as a fast-forward
$ echo three >> f; git add f; git commit -m c1 > /dev/null; git push
pushed master to origin
$ cd ../b; git pull
~ Fast-forward to [0-9a-f]{10}
$ tail -1 f; git log --oneline | wc -l
three
~ \s*3
$ git pull
Already up to date.

# --- both sides change different files: pull makes a merge commit
$ echo bee > bfile; git add bfile; git commit -m b1 > /dev/null
$ cd ../c; echo cee > cfile; git add cfile; git commit -m c2 > /dev/null; git push
pushed master to origin
$ cd ../b; git push
...
? 1
$ git pull
Merge made
$ ls; git log -n 1 | grep -c Merge:
bfile
cfile
f
g
1
$ git log -n 1 | grep "Merge branch"
~     Merge branch 'master' of /sd/tmp/bt/bare.git
$ git push
pushed master to origin

# --- both sides change the same line: conflict, fix, commit, push
$ cd ../c; git pull > /dev/null; echo c-line > f; git add f; git commit -m c3 > /dev/null; git push
pushed master to origin
$ cd ../b; echo b-line > f; git add f; git commit -m b2 > /dev/null; git pull
CONFLICT: f
pull: merge conflicts: fix them, then git add and git commit
? 1
$ grep -c '^<<<<<<<' f; grep -c '^>>>>>>>' f; git status --porcelain
1
1
UU f
$ git commit -m merge
commit: unmerged files: fix the conflicts, then git add them
? 1
$ git pull
pull: a merge is in progress: fix the conflicts, then git add and git commit
? 1
$ echo merged > f; git add f; git status --porcelain
M  f
$ git commit -m "merge c3" > /dev/null; echo $?; git log -n 1 | grep -c Merge:
0
1
$ git push
pushed master to origin
$ cd ../c; git pull; cat f
~ Fast-forward to [0-9a-f]{10}
merged

# --- errors
$ cd ..; git status
~ Unable to open repository .*
? 1
$ git pull
~ Unable to open repository .*
? 1
$ git nosuch
Command not found: nosuch
? 1
