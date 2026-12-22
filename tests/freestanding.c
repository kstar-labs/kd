/* SPDX-License-Identifier: MIT */
#include "kd.h"

static bool probe_event_wait(void *ctx, void *handle, uint64_t timeout_ns)
{
    (void)ctx;
    (void)handle;
    (void)timeout_ns;
    return false;
}

static bool probe_irq_request(void *ctx, void (*handler)(void *), void *arg)
{
    (void)ctx;
    (void)handler;
    (void)arg;
    return true;
}

static const struct kd_host_ops g_ops = {
    .event_wait = probe_event_wait,
};

static const struct kd_irq_ops g_irq_ops = {
    .request = probe_irq_request,
};

int kd_freestanding_probe(void)
{
    struct kd_host host = { .ops = &g_ops, .ctx = NULL };
    struct kd_irq irq = { .ops = &g_irq_ops, .ctx = NULL };
    struct kd_event event = { .host = &host, .handle = NULL };

    (void)kd_host_valid(&host);
    (void)kd_now_ns(&host);
    (void)kd_event_wait(&event);
    (void)kd_irq_request(&irq, 0, NULL);
    return 0;
}
