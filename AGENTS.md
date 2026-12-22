# kd agent notes

- `kd` is the cross-kernel driver runtime contract. It depends only on `ktypes`
  and must not include `kt`, `km`, `kb`, `ks`, `kvirtio`, `klwip` or `klwext4`.
- The public header is header-only (`static inline` wrappers). Keep hot paths
  inline; do not add hidden global state, locks or blocking.
- All OS-specific behavior belongs behind `kd_host_ops` (alloc/free/time, DMA
  mapping, event/mutex, worker creation).
- `kd_event` is a binary event: signal sets it, wait consumes it. Do not change
  to a counting event without updating all users and host contracts.
- IRQ is an object with `kd_irq_ops`, not a global host-op. A bus/transport
  supplies it so drivers do not encode vector/SPI details.
- Keep `kd_worker` as a host-created thread plus an entry callback. Do not
  implement a scheduler inside kd.
- Add tests for each API/lifecycle change. Run `make check`.
