# The image library (task 17.6b): `imgsmoke -c W H FILE` runs img_convert (sdk/image/) on the
# fixtures in /sys/tests. No card needed.
% timeout 90

$ /sys/tests/imgsmoke -c 32 32
usage: imgsmoke file...
       imgsmoke -c W H file...
       imgsmoke -m file...
       imgsmoke -j SCALE file...
       imgsmoke -p N file...
? 2

# --- every fixture fits the box and keeps its 4:3
$ /sys/tests/imgsmoke -c 32 32 /sys/tests/img.png /sys/tests/img.jpg /sys/tests/imgp.jpg /sys/tests/img.gif /sys/tests/img.bmp
~ /sys/tests/img.png: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms
~ /sys/tests/img.jpg: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms
~ /sys/tests/imgp.jpg: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms
~ /sys/tests/img.gif: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms
~ /sys/tests/img.bmp: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms

# --- a picture that fits is not scaled
$ /sys/tests/imgsmoke -c 100 100 /sys/tests/img.png
~ /sys/tests/img.png: -> 64 x 48, .*

# --- the big one keeps 4:3
$ /sys/tests/imgsmoke -c 320 240 /sys/tests/big.jpg
~ /sys/tests/big.jpg: -> 320 x 240, FVB \d+ bytes \((raw|rle)\), \d+ ms
$ /sys/tests/imgsmoke -c 100 100 /sys/tests/big.jpg
~ /sys/tests/big.jpg: -> 100 x 75, .*

# --- not an image
$ /sys/tests/imgsmoke -c 32 32 /sys/tests/hello.txt; echo $?
~ /sys/tests/hello.txt: error: .*
1
