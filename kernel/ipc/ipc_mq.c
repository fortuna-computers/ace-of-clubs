// Message queues: the table of queues, their names and holders, and the
// waits. See ipc.h. One lock guards the table and every queue's messages;
// it is held only to copy a message or change the table, never while
// waiting.
#include "ipc.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "ipc_own.h"
#include "mq_buf.h"

static const char *TAG = "ipc";

struct ipc_mq {
    char name[IPC_MQ_NAME_MAX + 2];   // "" once unlinked
    int holders;
    mq_buf_t buf;
    // Given when a message arrives (readable) or leaves (writable). A
    // binary semaphore wakes one waiter; whoever finds more messages (or
    // more room) after its turn gives it again for the next one.
    SemaphoreHandle_t readable;
    SemaphoreHandle_t writable;
};

static ipc_mq_t *table[IPC_MQ_MAX];
static SemaphoreHandle_t lock;
static StaticSemaphore_t lock_space;

static void take(void)
{
    xSemaphoreTake(lock, portMAX_DELAY);
}

static void give(void)
{
    xSemaphoreGive(lock);
}

int ipc_init(void)
{
    if (lock == NULL)
        lock = xSemaphoreCreateMutexStatic(&lock_space);
    return ipc_mount_dir();
}

// The named queue called name, or NULL. Under the lock.
static ipc_mq_t *find(const char *name)
{
    for (int i = 0; i < IPC_MQ_MAX; i++) {
        if (table[i] != NULL && strcmp(table[i]->name, name) == 0)
            return table[i];
    }
    return NULL;
}

static void queue_free(ipc_mq_t *q)
{
    if (q->readable != NULL)
        vSemaphoreDelete(q->readable);
    if (q->writable != NULL)
        vSemaphoreDelete(q->writable);
    heap_caps_free(q->buf.data);
    free(q);
}

// A new queue with no name and no holders, or NULL when memory runs out.
static ipc_mq_t *queue_new(long maxmsg, long msgsize)
{
    ipc_mq_t *q = calloc(1, sizeof *q);
    if (q == NULL)
        return NULL;
    // The messages in PSRAM: internal RAM is scarce, and a queue is not
    // speed-critical.
    size_t bytes = mq_buf_bytes((size_t)maxmsg, (size_t)msgsize);
    char *data = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    mq_buf_init(&q->buf, data, (size_t)maxmsg, (size_t)msgsize);
    q->readable = xSemaphoreCreateBinary();
    q->writable = xSemaphoreCreateBinary();
    if (data == NULL || q->readable == NULL || q->writable == NULL) {
        queue_free(q);
        return NULL;
    }
    return q;
}

int ipc_mq_open(const char *name, int oflag, long maxmsg, long msgsize, ipc_mq_t **out)
{
    int err = mq_check_name(name);
    if (err != 0)
        return err;
    if (lock == NULL)
        return -ENOSYS;   // ipc_init not called
    bool create = (oflag & O_CREAT) != 0;
    if (create) {
        if (maxmsg == 0 && msgsize == 0) {
            maxmsg = IPC_MQ_MAXMSG_DEFAULT;
            msgsize = IPC_MQ_MSGSIZE_DEFAULT;
        }
        err = mq_check_sizes(maxmsg, msgsize);
        if (err != 0)
            return err;
    }

    take();
    ipc_mq_t *q = find(name);
    if (q != NULL) {
        if (create && (oflag & O_EXCL)) {
            give();
            return -EEXIST;
        }
        q->holders++;
        give();
        *out = q;
        return 0;
    }
    if (!create) {
        give();
        return -ENOENT;
    }
    int slot = -1;
    for (int i = 0; i < IPC_MQ_MAX && slot < 0; i++) {
        if (table[i] == NULL)
            slot = i;
    }
    if (slot < 0) {
        give();
        ESP_LOGW(TAG, "%s: not created, all %d queues are in use", name, IPC_MQ_MAX);
        return -ENOSPC;
    }
    // Made under the lock, so two processes creating one name get one
    // queue; allocation does not wait on anything that takes this lock.
    q = queue_new(maxmsg, msgsize);
    if (q == NULL) {
        give();
        ESP_LOGW(TAG, "%s: no memory for %ld x %ld bytes", name, maxmsg, msgsize);
        return -ENOMEM;
    }
    strcpy(q->name, name);
    q->holders = 1;
    table[slot] = q;
    give();
    *out = q;
    return 0;
}

ipc_mq_t *ipc_mq_ref(ipc_mq_t *q)
{
    take();
    q->holders++;
    give();
    return q;
}

void ipc_mq_release(ipc_mq_t *q)
{
    take();
    bool last = --q->holders == 0;
    if (last) {
        for (int i = 0; i < IPC_MQ_MAX; i++) {
            if (table[i] == q)
                table[i] = NULL;
        }
    }
    give();
    // No one waits on it: a waiter is a holder.
    if (last)
        queue_free(q);
}

int ipc_mq_unlink(const char *name)
{
    int err = mq_check_name(name);
    if (err != 0)
        return err;
    if (lock == NULL)
        return -ENOENT;
    take();
    ipc_mq_t *q = find(name);
    if (q != NULL)
        q->name[0] = '\0';
    give();
    return q != NULL ? 0 : -ENOENT;
}

// Ticks left of a wait of ticks that began at start; portMAX_DELAY stays.
static TickType_t ticks_left(unsigned ticks, TickType_t start)
{
    if (ticks == portMAX_DELAY)
        return portMAX_DELAY;
    TickType_t waited = xTaskGetTickCount() - start;
    return waited >= ticks ? 0 : ticks - waited;
}

int ipc_mq_send(ipc_mq_t *q, const void *msg, size_t len, unsigned ticks)
{
    TickType_t start = xTaskGetTickCount();
    for (;;) {
        take();
        int err = mq_buf_put(&q->buf, msg, len);
        bool room_left = q->buf.count < q->buf.maxmsg;
        give();
        if (err == 0) {
            xSemaphoreGive(q->readable);
            if (room_left)
                xSemaphoreGive(q->writable);   // the next sender's turn
            return 0;
        }
        TickType_t left = ticks_left(ticks, start);
        if (err != -EAGAIN || left == 0)
            return err;
        xSemaphoreTake(q->writable, left);
    }
}

ssize_t ipc_mq_receive(ipc_mq_t *q, void *buf, size_t len, unsigned ticks)
{
    TickType_t start = xTaskGetTickCount();
    for (;;) {
        take();
        ssize_t n = mq_buf_take(&q->buf, buf, len);
        bool more = q->buf.count > 0;
        give();
        if (n >= 0) {
            xSemaphoreGive(q->writable);
            if (more)
                xSemaphoreGive(q->readable);   // the next receiver's turn
            return n;
        }
        TickType_t left = ticks_left(ticks, start);
        if (n != -EAGAIN || left == 0)
            return n;
        xSemaphoreTake(q->readable, left);
    }
}

// Under the lock.
static void info_of(const ipc_mq_t *q, ipc_mq_info_t *out)
{
    strcpy(out->name, q->name);
    out->maxmsg = (long)q->buf.maxmsg;
    out->msgsize = (long)q->buf.msgsize;
    out->curmsgs = (long)q->buf.count;
    out->holders = q->holders;
}

void ipc_mq_info(ipc_mq_t *q, ipc_mq_info_t *out)
{
    take();
    info_of(q, out);
    give();
}

size_t ipc_mq_list(ipc_mq_info_t *out, size_t max)
{
    size_t n = 0;
    if (lock == NULL)
        return 0;
    take();
    for (int i = 0; i < IPC_MQ_MAX && n < max; i++) {
        if (table[i] != NULL && table[i]->name[0] != '\0')
            info_of(table[i], &out[n++]);
    }
    give();
    return n;
}

bool ipc_mq_find_info(const char *name, ipc_mq_info_t *out)
{
    if (lock == NULL || mq_check_name(name) != 0)
        return false;
    take();
    ipc_mq_t *q = find(name);
    if (q != NULL)
        info_of(q, out);
    give();
    return q != NULL;
}
