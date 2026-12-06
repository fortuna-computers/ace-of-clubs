// kshell's system inspection commands: heap (ESP-IDF's heaps by kind of
// RAM) and tasks (every FreeRTOS task, kernel tasks and processes alike).
#include "kshell_sys.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "kshell_files.h"
#include "proc.h"

// The heaps heap shows, by the capability that picks them.
static const struct {
    const char *name;
    uint32_t caps;
} heaps[] = {
    { "internal", MALLOC_CAP_INTERNAL },
    { "PSRAM", MALLOC_CAP_SPIRAM },
    { "DMA", MALLOC_CAP_DMA },
};

void kshell_cmd_heap(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: heap\n");
        return;
    }
    kshell_print(tty, "Heap (KB)     total     free  largest  min free\n");
    for (size_t i = 0; i < sizeof heaps / sizeof heaps[0]; i++) {
        multi_heap_info_t info;
        heap_caps_get_info(&info, heaps[i].caps);
        kshell_print(tty, "%-10s  %7u  %7u  %7u  %8u\n", heaps[i].name,
                     (unsigned)(heap_caps_get_total_size(heaps[i].caps) / 1024),
                     (unsigned)(info.total_free_bytes / 1024),
                     (unsigned)(info.largest_free_block / 1024),
                     (unsigned)(info.minimum_free_bytes / 1024));
    }

    // What programs hold, out of the numbers above (ps has it per process).
    proc_info_t rows[PROC_MAX];
    size_t count = proc_list(rows, PROC_MAX);
    size_t psram = 0, fast = 0, holders = 0;
    for (size_t i = 0; i < count; i++) {
        psram += rows[i].mem_psram;
        fast += rows[i].mem_fast;
        if (rows[i].mem_psram > 0 || rows[i].mem_fast > 0)
            holders++;
    }
    kshell_print(tty, "Programs hold %zu bytes of PSRAM and %zu of internal RAM (%zu %s).\n",
                 psram, fast, holders, holders == 1 ? "process" : "processes");
}

static const char *task_state_text(eTaskState state)
{
    switch (state) {
    case eRunning:   return "run";
    case eReady:     return "ready";
    case eBlocked:   return "block";
    case eSuspended: return "susp";
    case eDeleted:   return "dead";
    default:         return "?";
    }
}

static int by_name(const void *a, const void *b)
{
    return strcmp(((const TaskStatus_t *)a)->pcTaskName, ((const TaskStatus_t *)b)->pcTaskName);
}

void kshell_cmd_tasks(tty_t *tty, int argc, char **argv)
{
    (void)argv;
    if (argc != 1) {
        kshell_print(tty, "usage: tasks\n");
        return;
    }
    // Room for a few tasks started between counting and listing.
    UBaseType_t max = uxTaskGetNumberOfTasks() + 4;
    TaskStatus_t *list = malloc(max * sizeof *list);
    if (list == NULL) {
        kshell_print(tty, "tasks: out of memory for %u tasks\n", (unsigned)max);
        return;
    }
    configRUN_TIME_COUNTER_TYPE total;   // time since boot, in run-time counter units
    UBaseType_t count = uxTaskGetSystemState(list, max, &total);
    qsort(list, count, sizeof *list, by_name);

    // CPU: share of one core's time since boot, in tenths of a percent.
    kshell_print(tty, "NAME              STATE  PRIO  CORE  STACK FREE    CPU\n");
    for (UBaseType_t i = 0; i < count; i++) {
        const TaskStatus_t *t = &list[i];
        BaseType_t core = xTaskGetCoreID(t->xHandle);
        char core_text[12];
        if (core == tskNO_AFFINITY)
            strcpy(core_text, "any");
        else
            snprintf(core_text, sizeof core_text, "%d", (int)core);
        unsigned permille = total > 0 ? (unsigned)(t->ulRunTimeCounter * 1000 / total) : 0;
        kshell_print(tty, "%-16s  %-5s  %4u  %4s  %10u  %3u.%u%%\n", t->pcTaskName,
                     task_state_text(t->eCurrentState), (unsigned)t->uxCurrentPriority,
                     core_text, (unsigned)t->usStackHighWaterMark, permille / 10, permille % 10);
    }
    free(list);
}
