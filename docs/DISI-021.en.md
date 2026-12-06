# DISI-021

[中文](https://github.com/Luxumwww/fiio-disc-mod-firmware/releases/tag/DISI-021) · **English**

Community firmware for the SNOWSKY DISC, based on official V2.57, for the Ingenic X2000 model with 256 MiB NAND. Player **Host 1.3.264 / UI 1.10.264**.

## Changes

- 2.4G Direct reception for system audio sent by a phone over Wi-Fi Direct.
- Cover-art backgrounds for Bluetooth reception and an updated Lissajous component.

## Downloads and installation

| File | Purpose |
| --- | --- |
| [DISI-021.zip](https://github.com/Luxumwww/fiio-disc-mod-firmware/releases/download/DISI-021/DISI-021.zip) | Windows firmware package with flashing tools, drivers and a Chinese guide |
| [DISC-Direct-KernelSU-0.6.13.zip](https://github.com/Luxumwww/fiio-disc-mod-firmware/releases/download/DISI-021/DISC-Direct-KernelSU-0.6.13.zip) | Android Direct audio helper module |
| [DISC-direct-0.6.4.apk](https://github.com/Luxumwww/fiio-disc-mod-firmware/releases/download/DISI-021/DISC-direct-0.6.4.apk) | DISC Direct Android app |
| [DISI-021-community-source.zip](https://github.com/Luxumwww/fiio-disc-mod-firmware/releases/download/DISI-021/DISI-021-community-source.zip) | Player and phone source code, including FM and Syncthing development records |
| [SHA256SUMS.txt](https://github.com/Luxumwww/fiio-disc-mod-firmware/releases/download/DISI-021/SHA256SUMS.txt) | Download checksums |

Extract the player package completely. Run **02-备份.bat** to back up your player, then **03-刷入.bat** to flash it. To restore, run **04-恢复备份.bat** and select your own backup. USB and wireless debugging are disabled by default.

Install KernelSU on the phone first. Install the helper module and follow its installer's instructions, install the APK, then grant the app root access through KernelSU. Enter **2.4G 直连** on the player and complete pairing in the **DISC 直连** phone app. System-audio capture checks the ROM versions of audioserver and libaudioclient.so. The reference phone is a vivo V2232A running Android 16. Other ROMs or models may need adaptation.

## FM development

FM has not been applied to DISI-021. Power control, tuning and RSSI readback work with some module firmware. Digital audio clocks from the host have been measured.

The current blocker is valid FM audio output from the module over PCM/I²S. In the latest comparison, the host supplied approximately **1.53 MHz bit clock** and **48 kHz synchronization**, while the PD04 input connected to AP6212 pin 25 still showed no valid data changes. PCM that can reproduce a radio program has not been captured. Module-firmware routing or the output-enable sequence is the leading area for investigation. The root cause remains unresolved.

Earlier experiments required corrections to DMA descriptors, capture startup and clock-source configuration. Successful command responses, recording-file size or constant samples alone cannot establish a working audio path. Sources and the current findings are under [experimental/fm](../experimental/fm).

## Syncthing development

Syncthing mode was withdrawn because of performance limitations and has not been applied to DISI-021. Memory use, scanning/indexing and microSD writeback pressure affected sustained operation, with out-of-memory events during development. Experiments included reduced memory targets and concurrency, suspending and restoring background services, single-instance locking and dirty-page writeback adjustments. Some short-term results improved, but sustained operation did not meet the project's requirements.

Integration code, folder selection, status display, the Host 1.3.273 development snapshot and resource-management code are preserved under [experimental/syncthing](../experimental/syncthing).

## Source and verification

The current player's 25 components were read and 163 component-file checks passed. Three associated Bluetooth-cover and Lissajous build artifacts match the device by checksum. This release uses the previously checked player images. Source archival and release-asset checks are complete. Full cross-compilation and flashing of the complete public package onto hardware remain unverified.

The [current module index](播放器当前模块与源码.md) and [experimental status notes](FM与Syncthing开发状态.md) provide detailed source and build references in Chinese.

The source snapshot is [DISI-021-source-20261207-r2](https://github.com/Luxumwww/fiio-disc-mod-firmware/tree/DISI-021-source-20261207-r2). Download DISI-021-community-source.zip or use that source tag for the assembled sources. GitHub's automatically generated source archives under the original DISI-021 firmware tag correspond to its original release commit.
