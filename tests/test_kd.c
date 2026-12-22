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
    unsigned dma_allocs;
    unsigned event_signals;
    unsigned mutex_locks;
    unsigned workers;
    unsigned log_calls;
    unsigned netdev_regs;
    unsigned blkdev_regs;
    uint64_t now;
    struct fake_worker *last_worker;
    char last_log[32];
    struct kd_netdev *last_netdev;
    struct kd_blkdev *last_blkdev;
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

static bool fake_dma_alloc(void *ctx, size_t size, size_t align,
                           void **cpu, uint64_t *dma)
{
    struct fake_host *fake = ctx;
    void *ptr = malloc(size);

    (void)align;
    if (ptr == NULL)
        return false;
    fake->dma_allocs++;
    *cpu = ptr;
    *dma = (uint64_t)(uintptr_t)ptr + 0x20000ULL;
    return true;
}

static void fake_dma_free(void *ctx, void *cpu, uint64_t dma, size_t size)
{
    (void)ctx;
    (void)dma;
    (void)size;
    free(cpu);
}

static void fake_log(void *ctx, const char *text)
{
    struct fake_host *fake = ctx;
    size_t i = 0U;

    fake->log_calls++;
    if (text == NULL) {
        fake->last_log[0] = '\0';
        return;
    }
    while (i + 1U < sizeof(fake->last_log) && text[i] != '\0') {
        fake->last_log[i] = text[i];
        i++;
    }
    fake->last_log[i] = '\0';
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

static bool fake_netdev_register(void *ctx, struct kd_netdev *dev)
{
    struct fake_host *fake = ctx;

    fake->netdev_regs++;
    fake->last_netdev = dev;
    return true;
}

static void fake_netdev_unregister(void *ctx, struct kd_netdev *dev)
{
    struct fake_host *fake = ctx;

    (void)dev;
    fake->netdev_regs--;
}

static bool fake_blkdev_register(void *ctx, struct kd_blkdev *dev)
{
    struct fake_host *fake = ctx;

    fake->blkdev_regs++;
    fake->last_blkdev = dev;
    return true;
}

static void fake_blkdev_unregister(void *ctx, struct kd_blkdev *dev)
{
    struct fake_host *fake = ctx;

    (void)dev;
    fake->blkdev_regs--;
}

static const struct kd_host_ops g_ops = {
    .alloc = fake_alloc,
    .free = fake_free,
    .now_ns = fake_now_ns,
    .log = fake_log,
    .dma_map = fake_dma_map,
    .dma_unmap = fake_dma_unmap,
    .dma_alloc = fake_dma_alloc,
    .dma_free = fake_dma_free,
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
    .netdev_register = fake_netdev_register,
    .netdev_unregister = fake_netdev_unregister,
    .blkdev_register = fake_blkdev_register,
    .blkdev_unregister = fake_blkdev_unregister,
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

static unsigned g_net_tx_segments;
static size_t g_net_tx_total;

static int fake_net_tx(void *ctx, const struct kd_net_segment *segments,
                       size_t segment_count, size_t total_len)
{
    (void)ctx;
    (void)segments;
    g_net_tx_segments += (unsigned)segment_count;
    g_net_tx_total += total_len;
    return 0;
}

static int fake_net_poll_rx(void *ctx, uint8_t *frame, size_t maxlen)
{
    (void)ctx;
    if (maxlen == 0U)
        return 0;
    frame[0] = 0xAAU;
    return 1;
}

static const struct kd_netdev_ops g_net_ops = {
    .tx = fake_net_tx,
    .poll_rx = fake_net_poll_rx,
};

static uint64_t g_blk_sector_count = 128U;
static uint32_t g_blk_sector_size = 512U;

static int fake_blk_read(void *ctx, uint64_t sector, void *buf,
                         uint32_t count)
{
    (void)ctx;
    (void)sector;
    (void)count;
    if (buf != NULL)
        *(uint8_t *)buf = 0x5AU;
    return 0;
}

static int fake_blk_write(void *ctx, uint64_t sector, const void *buf,
                          uint32_t count)
{
    (void)ctx;
    (void)sector;
    (void)buf;
    (void)count;
    return 0;
}

static int fake_blk_flush(void *ctx)
{
    (void)ctx;
    return 0;
}

static uint64_t fake_blk_count(void *ctx)
{
    (void)ctx;
    return g_blk_sector_count;
}

static uint32_t fake_blk_size(void *ctx)
{
    (void)ctx;
    return g_blk_sector_size;
}

static const struct kd_blkdev_ops g_blk_ops = {
    .read = fake_blk_read,
    .write = fake_blk_write,
    .flush = fake_blk_flush,
    .sector_count = fake_blk_count,
    .sector_size = fake_blk_size,
};

static unsigned g_bus_probes;

static bool fake_bus_match(const struct kd_device *dev,
                           const struct kd_driver *drv)
{
    (void)drv;
    return dev->id == 7U;
}

static int fake_bus_probe(struct kd_device *dev, const struct kd_driver *drv)
{
    (void)drv;
    g_bus_probes++;
    dev->driver_data = dev;
    return 0;
}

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
    struct kd_netdev netdev = { 0 };
    struct kd_blkdev blkdev = { 0 };
    struct kd_bus bus = { 0 };
    struct kd_device busdev;
    struct kd_driver busdrv = { 0 };
    struct kd_net_segment segment;
    uint8_t frame[8];
    void *cpu = NULL;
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
    CHECK(kd_dma_alloc(&host, 64U, 16U, &cpu, &dma));
    CHECK(cpu != NULL);
    CHECK(g_fake.dma_allocs == 1U);
    kd_dma_free(&host, cpu, dma, 64U);
    kd_log(&host, "hello");
    CHECK(g_fake.log_calls == 1U);
    CHECK(g_fake.last_log[0] == 'h');
    kd_log_hex64(&host, 0x1234ULL);
    CHECK(g_fake.log_calls == 2U);
    CHECK(g_fake.last_log[2] == '0');
    CHECK(g_fake.last_log[16] == '3');
    CHECK(g_fake.last_log[17] == '4');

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

    netdev.ops = &g_net_ops;
    netdev.ctx = NULL;
    netdev.mtu = 1500U;
    CHECK(kd_netdev_register(&host, &netdev) == KD_OK);
    CHECK(netdev.registered);
    CHECK(g_fake.netdev_regs == 1U);
    CHECK(g_fake.last_netdev == &netdev);
    segment.data = "abc";
    segment.len = 3U;
    CHECK(kd_netdev_tx(&netdev, &segment, 1U, 3U) == KD_OK);
    CHECK(g_net_tx_segments == 1U);
    CHECK(g_net_tx_total == 3U);
    CHECK(kd_netdev_poll_rx(&netdev, frame, sizeof(frame)) == 1);
    CHECK(frame[0] == 0xAAU);
    kd_netdev_unregister(&netdev);
    CHECK(!netdev.registered);
    CHECK(g_fake.netdev_regs == 0U);

    blkdev.ops = &g_blk_ops;
    blkdev.ctx = NULL;
    CHECK(kd_blkdev_register(&host, &blkdev) == KD_OK);
    CHECK(blkdev.registered);
    CHECK(g_fake.blkdev_regs == 1U);
    CHECK(kd_blkdev_read(&blkdev, 0U, frame, 1U) == 0);
    CHECK(frame[0] == 0x5AU);
    CHECK(kd_blkdev_write(&blkdev, 0U, frame, 1U) == 0);
    CHECK(kd_blkdev_flush(&blkdev) == 0);
    CHECK(kd_blkdev_sector_count(&blkdev) == 128U);
    CHECK(kd_blkdev_sector_size(&blkdev) == 512U);
    kd_blkdev_unregister(&blkdev);
    CHECK(!blkdev.registered);
    CHECK(g_fake.blkdev_regs == 0U);

    CHECK(kd_bus_init(&bus, &host, "test-bus"));
    kd_device_init(&busdev, "test-device", 7U, &irq, &local);
    busdrv.name = "test-driver";
    busdrv.match = fake_bus_match;
    busdrv.probe = fake_bus_probe;
    CHECK(kd_bus_register_device(&bus, &busdev));
    CHECK(!busdev.bound);
    CHECK(kd_bus_register_driver(&bus, &busdrv));
    CHECK(busdev.bound);
    CHECK(busdev.host == &host);
    CHECK(g_bus_probes == 1U);
    CHECK(busdev.driver == &busdrv);
    CHECK(busdrv.bus == &bus);
    CHECK(kd_bus_unregister_device(&bus, &busdev));
    CHECK(busdev.bus == NULL);
    CHECK(kd_bus_unregister_driver(&bus, &busdrv));

    CHECK(!kd_host_valid(NULL));
    CHECK(kd_alloc(NULL, 8U) == NULL);

    if (g_failures != 0) {
        fprintf(stderr, "kd: %d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("kd: %d checks passed\n", g_checks);
    return 0;
}
