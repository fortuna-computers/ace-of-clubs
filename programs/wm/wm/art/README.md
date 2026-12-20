# About card art

`about-card.png`: "01 of clubs A" by David Bellot, LGPL 2.1 or later,
https://commons.wikimedia.org/wiki/File:01_of_clubs_A.svg (Wikimedia's 250 px
thumbnail, unchanged; the 72 px one is refused, only standard sizes are served).

It was scaled once, not by the build: Pillow scaled the PNG to 72 px wide, snapped each pixel
to black (0) or the card's white (15) with alpha under 128 as transparent, and drew a
one-pixel black border. The corner indexes (the A and the small suit) were cut from the
source, scaled separately to 10x15 and 10x9 pixels, thresholded darker, and pasted at both
corners (rotated at the bottom).

The result is the image `about_card` of the UI art sheet (`art/ui/sheet.png`); the WM
embeds it as `wm_art_data.c` (`wm_start.c`, About). This PNG is kept for the credit and as
the source of the original.
