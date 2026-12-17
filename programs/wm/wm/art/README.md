# About card art

`about-card.png`: "01 of clubs A" by David Bellot, LGPL 2.1 or later,
https://commons.wikimedia.org/wiki/File:01_of_clubs_A.svg (Wikimedia's 250 px
thumbnail, unchanged; the 72 px one is refused, only standard sizes are served).

`about-card.fvb` (72x105, RLE, transparent color 1) was made once, not by the
build: Pillow scaled the PNG to 72 px wide, snapped each pixel to black (0) or
the card's white (15) with alpha under 128 as transparent, and drew a one-pixel
black border. The corner indexes (the A and the small suit) are too small after
scaling, so they were cut from the source, scaled separately to 10x15 and 10x9
pixels, thresholded darker, and pasted at both corners (rotated at the bottom); then

    fvb-convert --transparent 1 snapped.png about-card.fvb
    xxd -i about-card.fvb        # into about_card.h

`about_card.h` is what the WM embeds (`wm_start.c`, About).
