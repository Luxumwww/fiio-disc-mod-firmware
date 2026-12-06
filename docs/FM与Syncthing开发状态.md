# FM 与 Syncthing 开发状态

两项均未应用到 DISI-021，源码作为开发记录公开。

## FM

目前能控制部分固件的 FM 调谐和状态回读，主控数字音频时钟已有实测。卡在模组向 PCM/I²S 输出有效音频，未取得可还原电台节目的 PCM。优先排查模组固件路由与启用序列，根因尚未定论。源码与详细说明见 [FM 实验](../experimental/fm/README.md)。

## Syncthing

因内存、扫描索引和 TF 卡写回等性能限制撤销。低内存、并发与资源回收优化曾改善短时现场，持续使用仍未达到要求。源码与撤销原因见 [Syncthing 开发记录](../experimental/syncthing/README.md)。
