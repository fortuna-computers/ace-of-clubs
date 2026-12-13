# Example: threads

Four threads each add to a shared counter, protected by a mutex, and the main
thread waits for them. Threads share the process's memory and descriptors. See
[pthread.h](../posix/pthread.md); [threads.h](../posix/threads.md) has the same in
C11's names. Lua has no threads here.

## Example

C:

```c
#include <pthread.h>
#include <stdio.h>

#define THREADS 4
#define ROUNDS 1000

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static long counter;

static void *worker(void *arg)
{
    (void)arg;
    for (int i = 0; i < ROUNDS; i++) {
        pthread_mutex_lock(&lock);
        counter++;
        pthread_mutex_unlock(&lock);
    }
    return NULL;
}

int main(void)
{
    pthread_t t[THREADS];
    for (int i = 0; i < THREADS; i++) {
        if (pthread_create(&t[i], NULL, worker, NULL) != 0) {
            fprintf(stderr, "cannot create thread %d\n", i);
            return 1;
        }
    }
    for (int i = 0; i < THREADS; i++)
        pthread_join(t[i], NULL);
    printf("counter = %ld (expected %d)\n", counter, THREADS * ROUNDS);
    return 0;
}
```
