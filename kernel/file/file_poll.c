// Pollers: the tasks waiting in poll() for any of several files (file.h).
// A nudge is a FreeRTOS task notification on index POLL_INDEX; index 0 is
// left to others (kshell, ESP-IDF), so a stray nudge never wakes them.
// Every nudge wakes every poller, and each looks at its own files again:
// simple, and cheap with at most 64 of them.
#include "file_own.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define POLL_INDEX 1
#define POLLERS_MAX 64   // proc.h's PROC_THREADS_TOTAL: one per thread

_Static_assert(configTASK_NOTIFICATION_ARRAY_ENTRIES > POLL_INDEX,
               "sdkconfig: CONFIG_FREERTOS_TASK_NOTIFICATION_ARRAY_ENTRIES=2");

static TaskHandle_t pollers[POLLERS_MAX];
static portMUX_TYPE pollers_lock = portMUX_INITIALIZER_UNLOCKED;

bool file_poll_begin(void)
{
    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    // A nudge left from an earlier poll would only cost one extra look,
    // but clearing it keeps the first wait honest.
    ulTaskNotifyValueClearIndexed(self, POLL_INDEX, UINT32_MAX);
    bool added = false;
    taskENTER_CRITICAL(&pollers_lock);
    for (int i = 0; i < POLLERS_MAX && !added; i++) {
        if (pollers[i] == NULL) {
            pollers[i] = self;
            added = true;
        }
    }
    taskEXIT_CRITICAL(&pollers_lock);
    return added;
}

void file_poll_wait(unsigned ticks)
{
    ulTaskNotifyTakeIndexed(POLL_INDEX, pdTRUE, ticks);
}

void file_poll_end(void)
{
    TaskHandle_t self = xTaskGetCurrentTaskHandle();
    taskENTER_CRITICAL(&pollers_lock);
    for (int i = 0; i < POLLERS_MAX; i++) {
        if (pollers[i] == self) {
            pollers[i] = NULL;
            break;
        }
    }
    taskEXIT_CRITICAL(&pollers_lock);
}

void file_poll_wake(void)
{
    taskENTER_CRITICAL(&pollers_lock);
    for (int i = 0; i < POLLERS_MAX; i++) {
        if (pollers[i] != NULL)
            xTaskNotifyGiveIndexed(pollers[i], POLL_INDEX);
    }
    taskEXIT_CRITICAL(&pollers_lock);
}
