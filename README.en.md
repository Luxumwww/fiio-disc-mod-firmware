# FiiO DISC Community Firmware (DISI)

Community firmware for the SNOWSKY DISC (Ingenic X2000, 256 MiB NAND), based on stock V2.57. This repository only publishes flashing packages and release notes; source code is not published here.

[中文](README.md)

## Downloads

Get the files from [Releases](https://github.com/Luxumwww/fiio-disc-mod-firmware/releases):

| File | Purpose |
| --- | --- |
| `DISI-021.zip` | Windows flashing package for the player (tools, drivers and guide included) |
| `DISI-021-to-022-TF.zip` / `DISI-022-to-021-rollback-TF.zip` | 021 → 022 hot update and rollback (microSD module) |
| `DISI-02.zip` | DISI-02 player flashing package |
| `DISC-direct-0.6.4.apk` / `DISC-Direct-KernelSU-0.6.13.zip` | Android DISC Direct app and KernelSU helper module |
| `SHA256SUMS.txt` | Checksums |

## Flashing

Unzip the package fully and follow the included `先看教程.pdf` guide ([direct link](docs/先看教程.pdf), Chinese). **Back up your player before flashing.**

Flashing uses USB Boot / Cloner and writes the main system and feature partitions, overwriting settings and accounts stored there. It is not a stock OTA package you put on the microSD card. A two-partition backup cannot recover a damaged boot area or a fully erased NAND.

The public image has been verified by flashing it on hardware before release. This is a community modification, not affiliated with or endorsed by FiiO.

## Licensing and third-party notices

See [LICENSE](LICENSE), [LICENSE-DOCS.md](LICENSE-DOCS.md) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
