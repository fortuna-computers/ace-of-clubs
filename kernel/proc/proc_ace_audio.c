// The Ace of Clubs calls of <ace/audio.h>: the mixer's sound sources for
// programs (kernel/audio.h). Only the beep so far (11.3a).
#include <errno.h>

#include "audio.h"
#include <ace/audio.h>

int proc_ace_beep(void)
{
    esp_err_t err = audio_beep();
    if (err == ESP_ERR_INVALID_STATE) {   // the mixer did not start
        errno = ENODEV;
        return -1;
    }
    return 0;
}
