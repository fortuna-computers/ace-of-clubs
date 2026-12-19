# The image library (task 17.6b): `imgsmoke -c W H FILE` runs img_convert (sdk/image/) on the
# fixtures in /sd/tests. No card needed.
% timeout 90

$ /sd/tests/imgsmoke -c 32 32
usage: imgsmoke file...
       imgsmoke -c W H file...
       imgsmoke -m file...
       imgsmoke -j SCALE file...
       imgsmoke -p N file...
? 2

# --- every fixture fits the box and keeps its 4:3
$ /sd/tests/imgsmoke -c 32 32 /sd/tests/img.png /sd/tests/img.jpg /sd/tests/imgp.jpg /sd/tests/img.gif /sd/tests/img.bmp
~ /sd/tests/img.png: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms
~ /sd/tests/img.jpg: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms
~ /sd/tests/imgp.jpg: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms
~ /sd/tests/img.gif: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms
~ /sd/tests/img.bmp: -> 32 x 24, FVB \d+ bytes \((raw|rle)\), \d+ ms

# --- a picture that fits is not scaled
$ /sd/tests/imgsmoke -c 100 100 /sd/tests/img.png
~ /sd/tests/img.png: -> 64 x 48, .*

# --- the big one keeps 4:3
$ /sd/tests/imgsmoke -c 320 240 /sd/tests/big.jpg
~ /sd/tests/big.jpg: -> 320 x 240, FVB \d+ bytes \((raw|rle)\), \d+ ms
$ /sd/tests/imgsmoke -c 100 100 /sd/tests/big.jpg
~ /sd/tests/big.jpg: -> 100 x 75, .*

# --- photos over 1 megapixel (16.50): decoded straight to about the size shown, aspect kept
# photo.jpg: 3264x2448 baseline JPEG, decoded at 1/4 (816x612), then fitted
$ /sd/tests/imgsmoke -c 640 480 /sd/tests/photo.jpg
~ /sd/tests/photo.jpg: -> 640 x 480, FVB \d+ bytes \((raw|rle)\), \d+ ms
# wide.png: 1920x1080 PNG, read row by row shrunk by 2 (960x540), then fitted
$ /sd/tests/imgsmoke -c 640 480 /sd/tests/wide.png
~ /sd/tests/wide.png: -> 640 x 360, FVB \d+ bytes \((raw|rle)\), \d+ ms
# photop.jpg: 1280x853 progressive JPEG, over the full-size limit: the 1/8 preview (160x107)
$ /sd/tests/imgsmoke -c 640 480 /sd/tests/photop.jpg
~ /sd/tests/photop.jpg: -> 160 x 107, FVB \d+ bytes \((raw|rle)\), \d+ ms
# a small box takes a smaller scale and keeps the aspect
$ /sd/tests/imgsmoke -c 100 100 /sd/tests/photo.jpg
~ /sd/tests/photo.jpg: -> 100 x 75, .*

# --- not an image
$ /sd/tests/imgsmoke -c 32 32 /sd/tests/hello.txt; echo $?
~ /sd/tests/hello.txt: error: .*
1
