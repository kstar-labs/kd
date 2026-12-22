# kd

`kd` 是 k* 生态中的驱动运行时（driver runtime）最小库。它把驱动开发者需要
的 IRQ、event、mutex、worker、DMA 映射和时间/分配 API 统一起来，具体调度、
中断控制器、DMA 地址转换和同步实现由宿主通过 `kd_host_ops` 提供。

当前版本 **0.1.0**，contract 为 `kd-host-1`，只依赖 `ktypes`。第一版是
header-only 的：所有函数都是公共头里的 `static inline` 包装，不占独立对象。

## 设计边界

驱动只看到：

```text
kd_alloc / kd_free
kd_now_ns
kd_dma_map / kd_dma_unmap
kd_event_create / wait / wait_timeout / signal / destroy
kd_mutex_create / lock / unlock / destroy
kd_worker_create / destroy
kd_irq_request / ack / free
```

宿主提供：

```c
struct kd_host_ops {
    void *(*alloc)(void *ctx, size_t size);
    void (*free)(void *ctx, void *ptr);
    uint64_t (*now_ns)(void *ctx);
    bool (*dma_map)(...);
    void (*dma_unmap)(...);
    void *(*event_create)(void *ctx);
    ...
};
```

`event` 是二值事件：`signal` 置位并唤醒，成功 `wait` 消费。`wait_timeout`
超时不会清除事件。具体计数/锁/睡眠由宿主负责；`kd` 自己不含调度器、锁或
IRQ 控制器。

IRQ 不通过全局 host ops，而由 bus/transport 提供 `struct kd_irq` 对象：

```c
struct kd_irq_ops {
    bool (*request)(void *ctx, void (*handler)(void *), void *arg);
    void (*ack)(void *ctx);
    void (*free)(void *ctx);
};
```

这样驱动不需要知道 IRQ 是 x86 vector、AArch64 SPI，还是别的平台资源。

## 第一版覆盖

- `kd_irq_*`：由 transport/bus 提供；
- `kd_event_*`：宿主提供二值事件；
- `kd_mutex_*`：宿主映射到 `kt_mutex`；
- `kd_worker_*`：宿主创建内核线程；
- `kd_dma_map/unmap`：宿主做物理地址/DMA 转换；
- `kd_now_ns`；
- `kd_alloc/free`。

暂时不做 device/driver/bus 匹配、PM、热插拔、DTS/ACPI 和 sysfs。这些会在
runtime contract 稳定后叠加。

## 本地测试

```sh
make test
make check-freestanding
```

测试使用 fake host 验证 wrapper 生命周期、event 状态、mutex、worker、IRQ
对象和 DMA 透传。
