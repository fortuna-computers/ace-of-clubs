// High scores of the games (task 9.4e): $HOME/.scores, one "name value" line
// per game. Without $HOME, /sd/home.
#pragma once

#include <stdbool.h>

// Best score of game: 0 when the file or the line is missing.
long scores_get(const char *game);

// Writes value if it beats the stored one (higher, or lower when
// lower_is_better; a game with no line always takes it). Returns 1 if it did
// (a new best), 0 if not, -1 and errno on a write error (logged
// "scores: <path>: <strerror>"). The file is rewritten whole; other games'
// lines are kept.
int scores_put(const char *game, long value, bool lower_is_better);
