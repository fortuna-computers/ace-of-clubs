// gopher: the full-screen browser.
#pragma once
#include "gopher_url.h"

// Browse from start until the user quits. Returns the exit status.
int gopher_browse(const gopher_url_t *start);
