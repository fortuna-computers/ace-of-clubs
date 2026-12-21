# Solitaire

## What it does

Klondike. Seven columns (the tableau) are dealt with 1 to 7 cards, only the
last card of each face up. Build the four foundations (top right) up from the
ace to the king in each suit. On the columns, build down in alternating colors
(a red 6 on a black 7). Only a king goes on an empty column. The stock (top
left) turns cards over onto the waste; when it is empty, a click on it puts the
waste back (redeals are unlimited).

By default one card is drawn at a time. With `-3`, three are drawn and the
last three of the waste are fanned out; only the top one can be played.

## How to use it

Start it from the Start menu (**Games**, **Solitaire**) or run
`/sys/games/solitaire [-3] [-s seed]`. `-s` deals the game for that number
(the same number gives the same deal), useful for bug reports. It needs the
window manager; without it, it prints
`solitaire: can't reach the window manager: <reason>` and exits with status 1.
A bad argument prints `usage: solitaire [-3] [-s seed]` and exits with status 2.

The top line shows the time, the moves made and the fastest win (kept in
`$HOME/.scores`, see [Games](README.md)).

### Mouse

- **Drag** a face-up card to move it, with the cards on top of it when they
  form a run (alternating colors, descending). Drop it near the pile you want:
  the one the card overlaps most. A move the rules refuse, or a drop on
  nothing, sends the cards back.
- **Double-click** the top card of the waste or of a column to send it to the
  foundation that takes it.
- **Click the stock** to draw, or to redeal when it is empty.

When the stock and waste are empty and every card is face up, the game
finishes itself: one card goes to a foundation every tenth of a second.

### The clock and the best time

The clock starts with your first move and stops while the window does not have
the focus and when the game is won. A win is recorded when it is your fastest
("New best!"). Undo and redeals count as moves.

### Sound

A click when a card is placed, flipped or drawn, a softer one when a move is
refused or undone, a quiet rising blip for each card that reaches a foundation,
and a short tune when you win. There is no background tune.

## Keys

| Key | Does |
|---|---|
| Ctrl+Z | Undo the last move (as many times as you like) |
| F2 | New game |
| M | Mute or unmute |
| Esc | Quit |
