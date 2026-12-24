# 飞傲 DISC 官改固件（DISI）

基于官方 V2.57 的 SNOWSKY DISC 社区固件，适用于君正 X2000、256 MiB NAND 机型。本仓库只发布刷机包和更新说明，源码不在此公开。

[English](README.en.md)

## 下载

到 [Releases](https://github.com/Luxumwww/fiio-disc-mod-firmware/releases) 下载：

| 文件 | 用途 |
| --- | --- |
| `DISI-021.zip` | 播放器 Windows 刷机包，含工具、驱动和教程 |
| `DISI-021-to-022-TF.zip` / `DISI-022-to-021-rollback-TF.zip` | 021 → 022 热更新及回退包（TF 卡模块） |
| `DISI-02.zip` | DISI-02 播放器刷机包 |
| `DISC-direct-0.6.4.apk` / `DISC-Direct-KernelSU-0.6.13.zip` | Android「DISC 直连」App 和 KernelSU 辅助模块 |
| `SHA256SUMS.txt` | 下载校验值 |

## 刷入

下载 ZIP 完整解压，按包内“先看教程.pdf”操作（[单独下载教程](docs/先看教程.pdf)）。**先备份本机，再刷入。**

刷机通过 USB Boot / Cloner 写主系统和功能分区，会覆盖这些分区里的个人设置和账号；这不是放进 TF 卡的原厂 OTA 升级包。两分区备份不能替代启动区损坏或整片 NAND 清空后的完整救砖备份。备份请自行保存，不要上传到仓库。

发布前已完成整包实机刷入验证。此为社区修改版，与飞傲官方无隶属关系，“官改”指在官方固件基础上修改。

## 许可与第三方说明

说明文字、第三方组件及许可信息见 [LICENSE](LICENSE)、[LICENSE-DOCS.md](LICENSE-DOCS.md) 与 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
