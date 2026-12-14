# tar (sbase's, programs/sbase/tar.c): files in the scratch directory. -z runs
# /sys/sh/gzip on a pipe and waits for it. /sys/tests/hello.tgz was made on the PC
# with GNU tar: tar --format=ustar -czf hello.tgz hello (hello/a.txt "alpha",
# hello/sub/b.txt "beta").

# --- list and extract a file made by GNU tar
$ tar -tzf /sys/tests/hello.tgz
hello/
hello/a.txt
hello/sub/
hello/sub/b.txt
$ tar -xzf /sys/tests/hello.tgz; echo $?
0
$ cat hello/a.txt hello/sub/b.txt
alpha
beta
$ rm -rf hello
# --- plain round trip, no filter
$ mkdir src; echo alpha > src/a.txt; echo beta > src/b.txt
$ tar -cf t.tar src; echo $?
0
$ tar -tf t.tar
src
src/a.txt
src/b.txt
$ mkdir out; tar -xf t.tar -C out; echo $?; cmp out/src/a.txt src/a.txt; echo $?
0
0
# --- -z round trip; gunzip -c | tar -tf - proves tar waited for gzip
$ tar -czf t.tgz src; echo $?
0
$ gunzip -c t.tgz | tar -tf -
src
src/a.txt
src/b.txt
$ mkdir out2; tar -xzf t.tgz -C out2; echo $?; cmp out2/src/b.txt src/b.txt; echo $?
0
0
# --- -v names the entries, -m is accepted
$ mkdir out3; tar -xvzf t.tgz -C out3 | wc -l
~ \s*3
$ mkdir out4; tar -xmzf t.tgz -C out4; echo $?
0
# --- a 1 MB file survives a -z archive
% timeout 90
$ seq 1 150000 > big; tar -czf big.tgz big; echo $?
0
$ mkdir out5; tar -xzf big.tgz -C out5; echo $?; cmp out5/big big; echo $?
0
0
# --- -xzf on a plain tar: gzip -cdf passes it through
$ mkdir out6; tar -cf plain.tar src; tar -xzf plain.tar -C out6; echo $?
0
$ rm -rf out out2 out3 out4 out5 out6 src t.tar t.tgz big big.tgz plain.tar
# --- errors: corrupt archive, missing file, a filter that cannot start
$ echo junk > bad.tgz; tar -xzf bad.tgz
~ .*malformed.*
? 1
$ tar -xf nosuch.tar
~ .*nosuch\.tar.*
? 1
$ tar -cjf x.tbz /sys/tests/hello.tgz
~ .*spawn bzip2.*
? 1
$ rm -f bad.tgz x.tbz
