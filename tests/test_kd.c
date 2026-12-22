/* SPDX-License-Identifier: MIT */
#include "kd.h"

#include <stdio.h>
#include <stdlib.h>

static int g_checks;
static int g_failures;

#define CHECK(cond) \
    do { \
        g_checks++; \
        if (!(cond)) { \
            g_failures++; \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

struct fake_event {
    int signaled;
};

struct fake_mutex {
    int locked;
};

struct fake_worker {
    void (*entry)(void *);
    void *arg;
    uint32_t cpu;
    bool pinned;
    char name[16];
};

struct fake_host {
    unsigned allocs;
    unsigned frees;
    unsigned dma_maps;
    unsigned event_signals;
    unsigned mutex_locks;
    unsigned workers;
    uint64_t now;
    struct fake_worker *last_worker;
};

static struct fake_host g_fake;

static void *fake_alloc(void *ctx, size_t size)
{
    struct fake_host *fake = ctx;

    fake->allocs++;
    return malloc(size);
}

static void fake_free(void *ctx, void *ptr)
{
    struct fake_host *fake = ctx;

    fake->frees++;
    free(ptr);
}

static uint64_t fake_now_ns(void *ctx)
{
    return ((struct fake_host *)ctx)->now;
}

static bool fake_dma_map(void *ctx, void *va, size_t len,
                         enum kd_dma_dir dir, uint64_t *dma)
{
    struct fake_host *fake = ctx;

    (void)len;
    (void)dir;
    fake->dma_maps++;
    *dma = (uint64_t)(uintptr_t)va + 0x10000ULL;
    return true;
}

static void fake_dma_unmap(void *ctx, uint64_t dma, size_t len,
                           enum kd_dma_dir dir)
{
    (void)ctx;
    (void)dma;
    (void)len;
    (void)dir;
}

static void *fake_event_create(void *ctx)
{
    (void)ctx;
    return calloc(1U, sizeof(struct fake_event));
}

static void fake_event_destroy(void *ctx, void *handle)
{
    (void)ctx;
    free(handle);
}

static bool fake_event_wait(void *ctx, void *handle, uint64_t timeout_ns)
{
    struct fake_event *event = handle;

    (void)ctx;
    (void)timeout_ns;
    if (event->signaled) {
        event->signaled = 0;
        return true;
    }
    return false;
}

static void fake_event_signal(void *ctx, void *handle)
{
    struct fake_event *event = handle;

    ((struct fake_host *)ctx)->event_signals++;
    event->signaled = 1;
}

static void *fake_mutex_create(void *ctx)
{
    (void)ctx;
    return calloc(1U, sizeof(struct fake_mutex));
}

static void fake_mutex_destroy(void *ctx, void *handle)
{
    (void)ctx;
    free(handle);
}

static void fake_mutex_lock(void *ctx, void *handle)
{
    struct fake_mutex *mutex = handle;

    ((struct fake_host *)ctx)->mutex_locks++;
    mutex->locked = 1;
}

static void fake_mutex_unlock(void *ctx, void *handle)
{
    struct fake_mutex *mutex = handle;

    (void)ctx;
    mutex->locked = 0;
}

static void *fake_worker_create(void *ctx, const struct kd_worker_attr *attr,
                                void (*entry)(void *), void *arg)
{
    struct fake_host *fake = ctx;
    struct fake_worker *worker = calloc(1U, sizeof(*worker));

    if (worker == NULL)
        return NULL;
    worker->entry = entry;
    worker->arg = arg;
    if (attr != NULL) {
        worker->cpu = attr->cpu;
        worker->pinned = attr->pinned;
        if (attr->name != NULL) {
            size_t i = 0U;

            while (i + 1U < sizeof(worker->name) &&
                   attr->name[i] != '\0') {
                worker->name[i] = attr->name[i];
                i++;
            }
            worker->name[i] = '\0';
        }
    }
    fake->workers++;
    fake->last_worker = worker;
    return worker;
}

static void fake_worker_destroy(void *ctx, void *handle)
{
    (void)ctx;
    free(handle);
}

static const struct kd_host_ops g_ops = {
    .alloc = fake_alloc,
    .free = fake_free,
    .now_ns = fake_now_ns,
    .dma_map = fake_dma_map,
    .dma_unmap = fake_dma_unmap,
    .event_create = fake_event_create,
    .event_destroy = fake_event_destroy,
    .event_wait = fake_event_wait,
    .event_signal = fake_event_signal,
    .mutex_create = fake_mutex_create,
    .mutex_destroy = fake_mutex_destroy,
    .mutex_lock = fake_mutex_lock,
    .mutex_unlock = fake_mutex_unlock,
    .worker_create = fake_worker_create,
    .worker_destroy = fake_worker_destroy,
};

static void worker_entry(void *arg)
{
    (void)arg;
}

static unsigned g_irq_requests;
static unsigned g_irq_acks;
static unsigned g_irq_frees;

static bool fake_irq_request(void *ctx, void (*handler)(void *), void *arg)
{
    (void)ctx;
    (void)handler;
    (void)arg;
    g_irq_requests++;
    return true;
}

static void fake_irq_ack(void *ctx)
{
    (void)ctx;
    g_irq_acks++;
}

static void fake_irq_free(void *ctx)
{
    (void)ctx;
    g_irq_frees++;
}

static const struct kd_irq_ops g_irq_ops = {
    .request = fake_irq_request,
    .ack = fake_irq_ack,
    .free = fake_irq_free,
};

int main(void)
{
    struct kd_host host = {
        .ops = &g_ops,
        .ctx = &g_fake,
    };
    struct kd_event *event;
    struct kd_mutex *mutex;
    struct kd_worker *worker;
    struct kd_worker_attr attr = {
        .name = "test",
        .cpu = 1U,
        .pinned = true,
        .priority = 0,
    };
    struct kd_irq irq = {
        .ops = &g_irq_ops,
        .ctx = NULL,
    };
    uint64_t dma = 0U;
    int local;

    g_fake.now = 123456789ULL;
    CHECK(kd_host_valid(&host));
    CHECK(kd_now_ns(&host) == 123456789ULL);
    CHECK(kd_alloc(&host, 16U) != NULL);
    CHECK(g_fake.allocs == 1U);
    CHECK(kd_dma_map(&host, &local, sizeof(local), KD_DMA_TO_DEVICE,
                     &dma));
    CHECK(dma == (uint64_t)(uintptr_t)&local + 0x10000ULL);
    CHECK(g_fake.dma_maps == 1U);
    kd_dma_unmap(&host, dma, sizeof(local), KD_DMA_TO_DEVICE);

    event = kd_event_create(&host);
    CHECK(event != NULL);
    CHECK(!kd_event_wait(event));
    CHECK(!kd_event_wait_timeout(event, 1U));
    kd_event_signal(event);
    CHECK(g_fake.event_signals == 1U);
    CHECK(kd_event_wait(event));
    CHECK(!kd_event_wait(event));
    kd_event_signal(event);
    CHECK(kd_event_wait_timeout(event, 1U));
    kd_event_destroy(event);

    mutex = kd_mutex_create(&host);
    CHECK(mutex != NULL);
    kd_mutex_lock(mutex);
    CHECK(g_fake.mutex_locks == 1U);
    kd_mutex_unlock(mutex);
    kd_mutex_destroy(mutex);

    worker = kd_worker_create(&host, &attr, worker_entry, NULL);
    CHECK(worker != NULL);
    CHECK(g_fake.workers == 1U);
    CHECK(g_fake.last_worker != NULL);
    CHECK(g_fake.last_worker->entry == worker_entry);
    CHECK(g_fake.last_worker->cpu == 1U);
    CHECK(g_fake.last_worker->pinned);
    CHECK(g_fake.last_worker->name[0] == 't');
    CHECK(g_fake.last_worker->name[4] == '\0');
    kd_worker_destroy(worker);

    CHECK(kd_irq_request(&irq, worker_entry, NULL));
    CHECK(g_irq_requests == 1U);
    kd_irq_ack(&irq);
    CHECK(g_irq_acks == 1U);
    kd_irq_free(&irq);
    CHECK(g_irq_frees == 1U);

    CHECK(!kd_host_valid(NULL));
    CHECK(kd_alloc(NULL, 8U) == NULL);

    if (g_failures != 0) {
        fprintf(stderr, "kd: %d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("kd: %d checks passed\n", g_checks);
    return 0;
}
