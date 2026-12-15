# Game library overview

How a game on Ace of Clubs draws, and why the library looks the way it does.
The functions themselves are in [game.h](game-h.md).

## Commands, not pixels

The computer has no frame buffer of its own: the picture lives on the
graphics card, which is reached over an SPI link of about 150 KB a second.
At 60 frames a second that leaves about 2.5 KB per frame, far too little to
send pixels (one 320x240 frame is 38 KB at 4 bits a pixel). So the game
sends drawing commands and the card draws:

    game                    computer               graphics card
    game_rect(...)  --->  11 bytes queued
    game_image(...) --->   7 bytes queued
    end of draw()   --->  one batch  --- SPI --->  draws into the window

Each drawing call maps to one card command: `game_clear`, `game_pixel`,
`game_line`, `game_rect`, `game_circle`, `game_poly`, `game_text`,
`game_image` and `game_image_ex`. A 16x16 sprite costs 7 bytes (or 16 with
a sub-region), so about 150 sprites fit the budget of one frame; the card
itself draws much faster than that.

Colors are the card's palette, numbers 0 to 15.

## Always 320x240

A game always draws into 320x240 pixels, with (0, 0) at the top left. In a
window, that is the window's client part, which can't be resized. Drawing
outside it is clipped by the card. Full screen is the same 320x240 on the whole screen.

## Images live in card slots

`game_image_load` and `game_image_upload` send an FVB file (the card's
image format, 16 colors) to a slot on the card once; drawing it later costs
only a few bytes. A sprite sheet is one image, drawn a piece at a time with
`game_image_ex`, which can also flip and rotate.

The card can lose its slots: when kshell takes over the screen, for
example. The library keeps a copy of each image's file in memory and
uploads it again by itself, then tells the game to redraw everything with
a `GAME_EV_EXPOSE` event.

## The loop

`game_run` calls the game back:

    +--> events (keys, mouse, quit)    -> event()
    |    one fixed step, or a few      -> update()
    |    a frame                       -> draw(), then sent
    +--- wait until the next step is due

`update` runs at a fixed rate (`game_set_fps`, 60 by default), so the
game's speed does not depend on how fast frames are drawn. When the
computer falls behind, it runs up to 4 steps before drawing and drops the
rest of the late time rather than falling further behind. A frame is drawn
only after at least one step.

In a window, the window manager copies each batch to the card along with
every other program's drawing; a full frame with a clear and a few shapes
reaches about 40 frames a second there without the back buffer.

## Full screen

`game_open(title, GAME_FULLSCREEN)` runs the game full screen: the card
switches to 320x240 with a double buffer, so a frame is drawn in the hidden
buffer and shown whole by a swap, with no flicker. The game talks to the card
itself. With a window manager running, the game borrows the card from it:
the desktop, bar and other windows stop drawing and get no input until the
game closes or exits (or dies), then everything comes back. With no window
manager the game opens the card directly and the card returns to the text
terminal at `game_close`.

Frames are paced by the card: after each swap the card says when the frame
was shown (at the next VSync), and the game sends the next frame only then,
so the game runs at the screen's 60 frames a second without queueing frames
ahead. If that answer doesn't come within 100 ms the next frame goes out
anyway. Update steps keep their fixed rate meanwhile.

If the card is reset to text mode under the game (kshell ran), the library
sets the mode again, uploads the images again and sends `GAME_EV_EXPOSE`.

The way out of a game that doesn't answer is **Ctrl+Alt+Backspace**, which
leaves full screen and ends the program (see [game.h](game-h.md)).

### Switching between window and full screen

A running game moves between its window and full screen with Ctrl+Enter or
`game_fullscreen(bool)`; a game opened full screen under the window manager
can go back to a window the same way (one opened with no window manager
can't). A game's window title ends with " (Ctrl+Enter for full screen)" while
that switch is on (`game_set_toggle`). What survives: the images (same handles; the library uploads them
again to the card for the new place), the update loop and its timing, the
sound. What the game must do: redraw. After a switch it gets
`GAME_EV_KEY_UP` for every key it held, and `GAME_EV_EXPOSE` for the whole
area (on the way back from full screen, the one that follows the window's
return). Frames half built at the switch are dropped. The library logs
`game: full screen on` / `off` on stderr.

## Windows: back buffer and pacing

A window is double-buffered when the card has the memory for it (about
2 bytes per 4 pixels of the area, twice): a frame is drawn in the hidden
buffer and shown whole by a swap, with no flicker, and paced like full
screen (one frame at a time, on the card's "frame shown" event, 60 frames a
second; a minimized window gets none, so frames go out at most every
100 ms). Place the window at an even x for the best speed. When the card
has no memory for the buffer, the library logs `game: no card memory for a
back buffer: the window flickers` once and the window draws directly: a game
that clears and redraws every frame may then flicker a little, and games that
draw only what changed flicker less. Exposes (`GAME_EV_EXPOSE`) say which part of the
window the card has wiped; a game that clears every frame can ignore them.

## Input

Keys come as events (`GAME_EV_KEY_DOWN`, `GAME_EV_KEY_UP`, with the key's
USB HID code and its character) and as a state to ask at any time
(`game_key_down`). The card sends no key repeat to games: a held key is one
DOWN and, later, one UP. When the window loses the keyboard, the library
releases every held key with an UP event, so none stays pressed.
