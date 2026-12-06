# DWP2 对接规范

适用实现：DISI-021 播放器 Host 1.3.264 / UI 1.10.264。参考发送端：DISC 直连 App 0.6.4 + Android 模块 0.6.13。文档独立于刷入和恢复流程。

## P2P 与角色

| 项目 | 当前约定 |
|---|---|
| 手机 | Wi-Fi Direct Group Owner，P2P IPv4 `192.168.49.1/24` |
| DISC | Group Client，P2P IPv4 `192.168.49.2/24`，进入「2.4g Direct」后运行接收端 |
| WLAN | 参考 App 创建 `DIRECT-DISC-AUDIO`，2412 MHz。播放器识别 `DIRECT-DISC-*` |
| 主控 | 手机发起 TCP 到 `192.168.49.2:39490`，全会话保持这条连接 |
| 音频 | 手机发 UDP 到 `192.168.49.2:39491`，一个数据报承载一个 PCM 包 |
| 元数据/媒体按键 | 可选 UDP，参考手机绑定 `192.168.49.1:39489`，发送至 DISC `:39488` |

- 配对在 Wi-Fi Direct 层完成。播放器自动连接单个已保存的手机组 BSSID。更换手机时在播放器侧重新绑定实际手机组 BSSID。播放器自身 P2P device address 用于手机侧保存和授权，两种地址各有用途。手机组重建或地址变化时重新确认绑定。
- 当前播放器 UI 没有换绑入口。开发设备可通过已授权的维护流程更新 `/usr/data/disc-runtime/module-data/disc-bt-meter/direct-peer`，该文件为单行 ASCII MAC、LF、无 BOM。配对完成以实际 Wi-Fi Direct 组和接口 IP 为准。
- 所有 socket 走同一 P2P 接口。手机同时接入路由器时，仍需保证上述地址走 P2P。协议本身无加密和对端认证，使用已配对的私有链路。
- 手机取音与封包分离。现有取音后端只接受已验证的 `audioserver`、`libaudioclient.so`，换 ROM 时按系统文件版本适配取音和路由；送入 DWP2 的 PCM 约定一致。首轮互通可用生成的 PCM 测完网络及接收，再接手机音频后端。

## TCP 控制帧

整数均为无符号小端，偏移从 0 开始，按字段序列化。Magic 为 `0x44575032`，线上字节为 `32 50 57 44`。TCP 按 `28 + payload_bytes` 拆帧，持续接收，支持粘包和半包。已定义的一期消息使用表中固定长度，PING 可用小负载。

| 偏移 | 类型 | 含义 |
|---:|---|---|
| 0 | u32 | Magic |
| 4 | u16 | version = 2 |
| 6 | u16 | type |
| 8 | u32 | stream_id；会话 HELLO 用 0 |
| 12 | u64 | nonce；参考发送端填 `0x44575032` |
| 20 | u32 | payload_bytes |
| 24 | u32 | crc32 |
| 28 | bytes | payload |

CRC32 使用 IEEE/Zlib 参数。把偏移 24–27 清零后，对完整 28 字节头 + payload 校验。

| type | 消息 | 方向 | payload / 行为 |
|---:|---|---|---|
| 1 | HELLO | 手机 → DISC | 空；DISC 回 PONG，沿用 stream_id |
| 2 | OFFER | 手机 → DISC | 16 字节，4 个 u32，依次为 `rate_hz, channels=2, bits=32, frames_per_packet`；创建或替换音频流 |
| 3 | START | 手机 → DISC | 空；参考发送端在 OFFER 后发送；本版接收端兼容该帧 |
| 4 | NACK | DISC → 手机 | 8 字节，`u32 first_seq, u32 last_seq`，两端均包含 |
| 6 | STOP | 手机 → DISC | 空；结束当前传输会话，接收服务继续监听 |
| 7 / 8 | PAUSE / RESUME | 手机 → DISC | 空；用于控制接收端 PCM 读取；媒体按键走 UDP 侧通道 |
| 9 / 10 | PING / PONG | 手机 → DISC / DISC → 手机 | PONG 回显 PING 的 stream_id 和 payload |
| 12 | END | 手机 → DISC | 当前接收端兼容但不结束 PCM；短流的完成标记使用 UDP END flag |

类型 5、11 为枚举保留项，当前接收端未实现相应的在线状态/错误协商。TCP 类型 32–42 的旧媒体扩展不作为当前界面和按键的对接入口。

## UDP 音频包

格式为双声道有符号 32-bit little-endian PCM，L、R 交错，1 帧 = 8 字节。按真实源采样率报送，不给低规格音频虚报采样率。播放器原生直连入口支持 8000–384000 Hz 范围内的格式，具体 DAC 档位需实机核对。初次互通用 48000 Hz。

| 偏移 | 类型 | 含义 |
|---:|---|---|
| 0 | u32 | Magic |
| 4 | u16 | version_header = `0x0201` |
| 6 | u8 | type = 1（PCM） |
| 7 | u8 | codec = 1（S32LE） |
| 8 | u32 | stream_id，与 OFFER 一致 |
| 12 | u32 | seq，首包 1，逐包 +1，允许 u32 回绕 |
| 16 | u64 | sample_index，首帧 0，相邻包按前包 frames 累加；单位为双声道帧 |
| 24 | u32 | 高 24 位 `rate_hz`，低 8 位 `channels` |
| 28 | u32 | 高 16 位 `frames`，低 16 位 `payload_bytes` |
| 32 | u64 | sender_time_us，发送端单调时钟微秒，用于诊断 |
| 40 | u32 | crc32 |
| 44 | u32 | flags，允许 `RETRANSMISSION=1`、`END=2`、`FORMAT_CHANGE=4` |
| 48 | bytes | PCM，`payload_bytes = frames * 8` |

- `payload_bytes` 范围 8–1200，UDP 总长 56–1248。典型包帧数 `min(max(rate_hz // 500, 1), 150)`。44.1 kHz = 88，48 kHz = 96，96/192 kHz = 150。最后一包可短于典型包。
- CRC32 覆盖 `packet[0:40]` + PCM。偏移 40–47 的 CRC 和 flags 字段均在覆盖范围之外。重传保留原包的 seq、sample_index、sender_time_us 和 PCM，只把 flags OR 1，原 CRC 有效。
- 每个新流首包置 FORMAT_CHANGE。格式改变用新 stream_id + 新 OFFER，避免原生解码仍按旧格式取数。
- 发送端按 PCM 帧数和采样率定节拍，累计小数时钟误差。保留每流最近 4096 个包供 NACK；重传区间可跨 u32 回绕，且每次最多 4096 个包。

## 发送状态机

1. P2P 组就绪 → 连 TCP → HELLO → 确认可收 PONG。参考端每 1 s 发 PING，无 PONG 超过约 5 s 时重建 TCP，重连退避起点约 0.5 s。
2. 实际取到音频格式后选非零新 stream_id，发送 OFFER + START。独立实现可随后在同一 TCP 发带随机小 payload 的 PING，收到匹配的 PONG 再从 UDP 发 seq=1。这样用 TCP 顺序确保 OFFER 已处理。
3. 连续发送 PCM，同时接收 NACK。播放器按 seq 重排，并核对 sample_index。缺包不会由播放器用零补齐。超过约 250 ms 会计入 gap_timeout，接收端仍可等待重传。收到当前流不可补的 NACK 时，送新 OFFER 恢复；新流从 seq=1、sample_index=0 开始。
4. 切歌、重建取音会话、采样率改变时，旧 PCM 到尾部后换新 stream_id。参考手机给旧流约 300 ms 的 NACK 服务窗口。需明确流结束时可在最后一个含 PCM 的包置 END。新 OFFER 会重置播放器旧队列，新流按新格式预填后再出声；当前协议可用于切歌，跨流样本拼接和无缝尾音无保证。
5. 停止发送时发 STOP 并关闭当前 TCP。恢复连接时重新 HELLO + OFFER + START，重新建立序号和样本时钟。

DISI-021 的播放预填通常为 700 ms，高采样率受本机 PCM 环形缓冲容量限制。原生解码按播放节奏取数。接收端包重排的 80 ms 阈值和播放预填是不同指标。排通时持续推送至少 2 秒，避免把“已连但还在预填”误判为无声。短流可用最后实包的 END 提前排空。

## UDP 侧通道（可选，元数据/按键）

使用 `u32 LE[]` 按下列顺序编码，其后拼接变长数据。手机应使用同一个 UDP socket 发送元数据和接收按键。DISC 只收 P2P 来源 `192.168.49.1`，回发到最后一份有效元数据的源地址和源端口。

| Magic | 方向 | 字段（含 Magic） | 载荷 |
|---|---|---|---|
| `0x344d4444` | 手机 → DISC | `[magic, seq, rate_hz, bits, channels, bitrate_kbps, playback_state, duration_ms, position_ms, title_len, artist_len, album_len, cover_id, cover_format]` | 56 字节头 + 标题、艺术家、专辑 UTF-8 顺序拼接；限制 192/144/192 字节，不带 NUL；Android 播放状态 3=播放中；cover_id=0 清封面 |
| `0x34434444` | 手机 → DISC | `[magic, cover_id, offset, total_bytes]` | 16 字节头 + 封面片；offset 按 1024，除末片外每片 1024 字节，总长不超过 49152 字节 |
| `0x34414444` | DISC → 手机 | `[magic, id, action]` | 封面 action 0=已接收，4=请求重发；旧协议的 1/2/3 可按媒体命令处理 |
| `0x35414444` | DISC → 手机 | `[magic, command_seq, action]` | 1=切换播放/暂停，2=上一首，3=下一首，5=播放，6=暂停 |
| `0x354b4444` | 手机 → DISC | `[magic, command_seq, action]` | 命令回执，回显序号和动作 |

参考端每约 250 ms 发元数据。封面推荐格式 `cover_format=1`，JPEG、宽高均不超过 360；`0` 是旧 96×96×4 字节原始封面。命令按 `command_seq` 去重，重复包只重发回执。播放器约每 350 ms 重试，包含首发最多发送 4 次。回执表示命令已被手机接收，播放结果取后续媒体状态。DISC 实体音量与手机音量独立，本对接不定义同步音量。

## 构帧基准（Python 3）

```python
from struct import pack, pack_into
from zlib import crc32

MAGIC = 0x44575032

def control(kind, stream, payload=b"", nonce=MAGIC):
    header = bytearray(pack("<IHHIQII", MAGIC, 2, kind, stream, nonce, len(payload), 0))
    pack_into("<I", header, 24, crc32(header + payload))
    return bytes(header) + payload

def audio(stream, seq, sample_index, rate, pcm, sender_time_us, flags=0):
    if not 8 <= len(pcm) <= 1200 or len(pcm) % 8:
        raise ValueError("invalid S32LE stereo payload")
    frames = len(pcm) // 8
    header = bytearray(pack(
        "<IHBBIIQIIQII", MAGIC, 0x0201, 1, 1, stream, seq, sample_index,
        (rate << 8) | 2, (frames << 16) | len(pcm), sender_time_us, 0, flags,
    ))
    pack_into("<I", header, 40, crc32(header[:40] + pcm))
    return bytes(header) + pcm

hello = control(1, 0)
offer = control(2, 7, pack("<IIII", 48000, 2, 32, 96))
first = audio(7, 1, 0, 48000, pack("<ii", -1, 1), 123456, 4)
assert hello.hex() == "32505744020001000000000032505744000000000000000081df37ad"
assert offer.hex() == "325057440200020007000000325057440000000010000000554dea5080bb0000020000002000000060000000"
assert first.hex() == "3250574401020101070000000100000000000000000000000280bb000800010040e201000000000060d2ca7a04000000ffffffff01000000"
```

## 验证和接口映射

- 先验证静音 PCM 或测试素材。使用已授权的调试设备读 `/tmp/disc-runtime/direct-mode.state` 检查 `connected=1`，读 `/tmp/disc-runtime/dwp2.state` 核对 stream、rate、accepted 和 emitted 的增量，确保 crc_errors 无增长。
- 读 `/tmp/disc-runtime/dwp2-player.state`，确认 `running=1`、rate 与新流一致、blocks 和 bytes 持续增长。播放器内部 DAC 可读 `/proc/asound/card0/pcm3p/sub0/hw_params` 和 `status` 核对实际采样率与 RUNNING。Wi-Fi 已连、收包增长与 DAC 开始输出是不同验收条件。
- 用已知 PCM 检查 44.1 ↔ 48 ↔ 192 kHz 流切换、NACK 重传、暂停/继续、重连和媒体按键。观察开播预填与播放中断后的回填，结合 `queued_ms`、`start_buffer_ms`、`refills` 判断，不用 `dwp2.state` 的 `current_buffer_ms` 代替实际 PCM 队列。
- 源码基准（相对本文件）：`../../firmware_dev/module-projects/disc-bt-meter/1.3.264/source/firmware_dev/features/direct-wireless/` 下的 `dwp2/dwp2_protocol.[ch]`、`dwp2/dwp2_stream.[ch]`、`dwp2/dwp2d.c` 和 `metadata_ui.h`；发送端 `../../firmware_dev/module-projects/disc-direct/0.6.13/source/dwp2/dwp2_phone.c`。独立对接可直接复用 C 的打包/解包、序号和重传实现。
