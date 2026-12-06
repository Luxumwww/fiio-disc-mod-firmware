# DISC Direct KernelSU 模块（首版）

模块只提供原生音频/UPnP 服务和受控 Root 接口。Android App 负责 Wi-Fi Direct 配对、快捷开关和文件选择。

## 行为边界

- 不在开机时自动播放或创建 P2P 组。
- 不修改 `/system`、默认路由、音量或 DSP 配置。
- `ctl.sh stop` 只停止 `/proc/<pid>/exe` 已确认属于本模块 `audio-server` 的进程。
- 播放前由 App 传入实际 P2P IPv4 地址；服务端点仍是 `39484`，协议仍是 HTTP WAV + AVTransport。

## 接口

```sh
/data/adb/modules/disc-direct/ctl.sh start <phoneIp> <discIp> <absolute-wav-path>
/data/adb/modules/disc-direct/ctl.sh status
/data/adb/modules/disc-direct/ctl.sh discover
/data/adb/modules/disc-direct/ctl.sh renderer
/data/adb/modules/disc-direct/ctl.sh stop
```

`discover` 只发 SSDP；`renderer` 只读 GetTransportInfo。`start` 不发送播放命令。

## 构建

使用 Android NDK r27c、API 28：

```powershell
aarch64-linux-android28-clang.cmd -O2 -Wall -Wextra -pthread audio_server.c -o audio-server
```

将本目录打成 ZIP 即可由 KernelSU 安装；`customize.sh` 请求热安装，热安装脚本仅设置权限，不启动音频。打包与脚本约定参考 [KernelSU 模块文档](https://kernelsu.org/guide/module.md)。若当前 KernelSU 仍要求重启，以其安装器结果为准，不强制跳过重启动。
