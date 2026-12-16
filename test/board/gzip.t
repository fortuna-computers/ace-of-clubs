# gzip and gunzip (zlib in sdk/zlib/): files in the scratch directory.

$ cp /sys/tests/hello.txt f; cp /sys/tests/hello.txt orig
# --- a file made by GNU gzip
$ gunzip -c /sys/tests/hello.txt.gz
Hello from the ROM disk!
# --- round trip
$ gzip f; echo $?; test -f f; echo $?; test -f f.gz; echo $?
0
1
0
$ gunzip f.gz; echo $?; test -f f.gz; echo $?; cmp f orig; echo $?
0
1
0
# --- -k keeps the input, -c writes to stdout
$ gzip -k f; test -f f; echo $?; test -f f.gz; echo $?
0
0
$ gzip -c f | gunzip -c
Hello from the ROM disk!
$ gunzip -c f.gz | cmp - orig; echo $?
0
$ gunzip -kf f.gz; test -f f.gz; echo $?
0
$ rm f f.gz
# --- stdin to stdout
$ gzip < orig | gunzip
Hello from the ROM disk!
# --- an empty file
$ printf '' > empty; gzip empty; gunzip empty.gz; wc -c < empty
~ \s*0
% timeout 60
# --- a 27 KB text file (a listing of /sys) at -1 and -9
$ ls -lR /sys > big; cp big big1; cp big big9
$ gzip -1 big1; gzip -9 big9; echo $?
0
$ gunzip big1.gz big9.gz; cmp big1 big; echo $?; cmp big9 big; echo $?
0
0
$ gzip -1 -c big > c1; gzip -9 -c big > c9; wc -c c1 c9 | sort -n | head -n 1
~ \s*\d+ c9
$ rm big big1 big9 c1 c9 empty
# --- name rules
$ cp orig f; gzip -k f; gzip f
gzip: f.gz: already exists -- not overwritten
? 1
$ gzip -f f; echo $?
0
$ gzip f.gz
gzip: f.gz: already has .gz suffix -- unchanged
? 1
$ gunzip -k f.gz; gunzip f.gz; echo $?
gunzip: f: already exists -- not overwritten
1
$ gunzip -f f.gz; echo $?; cmp f orig; echo $?
0
0
$ gunzip f
gunzip: f: unknown suffix -- ignored
? 1
$ gzip -c orig > x.tgz; gunzip x.tgz; test -f x.tar; echo $?
0
$ rm -f x.tar f f.gz
# --- corrupt and plain input
$ echo garbage > bad.gz; gunzip bad.gz
gunzip: bad.gz: not in gzip format
? 1
$ test -f bad; echo $?; test -f bad.gz; echo $?
1
0
$ seq 1 50000 | gzip | head -n 40 > cut.gz; gunzip cut.gz; test -f cut; echo $?
gunzip: cut.gz: unexpected end of file
1
$ gzip -cdf orig
Hello from the ROM disk!
$ gzip -cdf < orig
Hello from the ROM disk!
$ rm -f bad.gz cut.gz
# --- two files, one missing
$ cp orig g; gzip nosuch g; echo $?; test -f g.gz; echo $?
gzip: nosuch: No such file or directory
1
0
$ gunzip g.gz
# --- usage and terminal
$ gzip -z
usage: gzip [-cdfk1-9] [file...]
? 1
$ gunzip -9
usage: gunzip [-cfk] [file...]
? 1
$ gzip < orig
gzip: compressed data not written to a terminal (use -f)
? 1
