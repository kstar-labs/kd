# kd agent notes

- `kd` is the cross-kernel driver SDK core. It depends only on `ktypes` and
  must not include `kt`, `km`, `kb`, `ks`, `kvirtio`, `klwip`, `klwext4` or
  any protocol/stack code.
- The public header is header-only (`static inline` wrappers). Keep hot paths
  inline; do not add hidden global state, locks or blocking.
- All OS-specific behavior belongs behind `kd_host_ops`: alloc/free/time, log,
  DMA map/alloc, event/mutex, worker creation, class registration.
- `kd_event` is a binary event: signal sets it, wait consumes it. Do not change
  to a counting event without updating all users and host contracts.
- IRQ is an object with `kd_irq_ops`, not a global host-op. A bus/transport
  supplies it so drivers do not encode vector/SPI details.
- `kd_bus` is generic and serialized by its own mutex. Probe/remove run in
  process context. Do not call a bus probe from IRQ context.
- Class contracts (`kd_netdev`, `kd_blkdev`) are vtables only. Do not put
  lwIP, lwext4, socket or filesystem policy in `kd`.
- `kd_dma_alloc` must return CPU and device addresses for contiguous DMA memory;
  `kd_dma_map` is for transient buffers. Do not reintroduce a direct-map API.
- Keep `kd_worker` as a host-created thread plus an entry callback. Do not
  implement a scheduler inside kd.
- Add tests for each API/lifecycle change. Run `make check`.
