// weather_icons: the icons and big digits as card images (17.17e). The slots are taken on the first
// upload; upload again on UI_LOST. The pictures come from weather_icons_art.
#pragma once
#include <stdbool.h>

#include "weather_api.h"

// Allocates the slots (once) and uploads every image; 0, or -1 with errno.
int wx_icons_upload(void);
// The slot of the icon (size 16 or 32; night is the day icon for kinds without one), -1 before the upload.
int wx_icon(wx_kind k, bool day, int size);
// The slot of the digit '0'-'9', '-' or the degree sign (0xB0); -1 for any other char or before the upload.
int wx_digit(int c);
