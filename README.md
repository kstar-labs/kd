# kd

`kd` 是 k* 生态中的驱动 SDK 核心库：提供驱动运行时、最小 device/driver/bus
模型和薄 class 接口。具体调度、中断控制器、DMA 地址转换和同步实现由宿主
通过 `kd_host_ops` 提供。

当前版本 **0.2.0**，contract 为 `kd-host-2`，只依赖 `ktypes`。库是
header-only 的：所有函数都是公共头里的 `static inline` 包装，不占独立对象。

## 设计边界

驱动只看到：

```text
kd_alloc / kd_free
kd_now_ns / kd_log
kd_dma_map / kd_dma_unmap
kd_dma_alloc / kd_dma_free
kd_event_create / wait / wait_timeout / signal / destroy
kd_mutex_create / lock / unlock / destroy
kd_worker_create / destroy
kd_irq_request / ack / free
kd_bus_init / kd_bus_register_* / kd_bus_unregister_*
kd_device_init
kd_netdev_register / tx / poll_rx / poll_done / tx_batch_*
kd_blkdev_register / read / write / flush / sector_count / sector_size
```

宿主提供：

```c
struct kd_host_ops {
    void *(*alloc)(void *ctx, size_t size);
    void (*free)(void *ctx, void *ptr);
    uint64_t (*now_ns)(void *ctx);
    void (*log)(void *ctx, const char *text);
    bool (*dma_map)(...);
    void (*dma_unmap)(...);
    bool (*dma_alloc)(...);
    void (*dma_free)(...);
    void *(*event_create)(void *ctx);
    ...
    void *(*worker_create)(...);
    bool (*netdev_register)(...);
    bool (*blkdev_register)(...);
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

## device / driver / bus

`kd_bus` 是一个由宿主 mutex 串行化的 device/driver 列表。驱动实现
`match/probe/remove`；总线核心不做 PCI、virtio、DTS 或 class 语义。probe 在
进程上下文执行，不能从 IRQ 上下文调用。

设备通过 `kd_device_init()` 初始化，总线在 probe 前把 `dev->host` 和
`dev->irq` 填好。驱动在 probe 中创建并注册 class 设备。

## class 接口

- `kd_netdev`：驱动提供 TX 分段列表、RX 轮询和 TX batching；宿主持有
  netif、worker、协议栈和锁；
- `kd_blkdev`：驱动提供同步 read/write/flush 和容量；宿主持有块层或文件系统。

class 只定义 vtable，不包含 lwIP、lwext4 或任何协议栈。

## 覆盖范围

- `kd_irq_*`、`kd_event_*`、`kd_mutex_*`、`kd_worker_*`；
- `kd_dma_map/unmap`、`kd_dma_alloc/free`；
- `kd_now_ns`、`kd_alloc/free`、`kd_log`；
- `kd_bus` / `kd_device` / `kd_driver`；
- `kd_netdev` / `kd_blkdev`。

仍未做：PM、热插拔、DTS/ACPI、sysfs、多设备 class 后端、复杂 IRQ 域/路由。
这些可以在 runtime/class contract 稳定后叠加。

## 本地测试

```sh
make check
```

测试使用 fake host 验证 wrapper 生命周期、event 状态、mutex、worker、IRQ、
DMA、log、class 注册和 device/driver 匹配。
