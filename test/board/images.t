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

# --- photos over 1 megapixel (16.50): decoded straight to about the size shown, aspect kept
# photo.jpg: 3264x2448 baseline JPEG, decoded at 1/4 (816x612), then fitted
$ /sys/tests/imgsmoke -c 640 480 /sys/tests/photo.jpg
~ /sys/tests/photo.jpg: -> 640 x 480, FVB \d+ bytes \((raw|rle)\), \d+ ms
# wide.png: 1920x1080 PNG, read row by row shrunk by 2 (960x540), then fitted
$ /sys/tests/imgsmoke -c 640 480 /sys/tests/wide.png
~ /sys/tests/wide.png: -> 640 x 360, FVB \d+ bytes \((raw|rle)\), \d+ ms
# photop.jpg: 1280x853 progressive JPEG, over the full-size limit: the 1/8 preview (160x107)
$ /sys/tests/imgsmoke -c 640 480 /sys/tests/photop.jpg
~ /sys/tests/photop.jpg: -> 160 x 107, FVB \d+ bytes \((raw|rle)\), \d+ ms
# a small box takes a smaller scale and keeps the aspect
$ /sys/tests/imgsmoke -c 100 100 /sys/tests/photo.jpg
~ /sys/tests/photo.jpg: -> 100 x 75, .*

# --- not an image
$ /sys/tests/imgsmoke -c 32 32 /sys/tests/hello.txt; echo $?
~ /sys/tests/hello.txt: error: .*
1
