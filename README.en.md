# FiiO DISC Community Firmware

[中文](README.md) · **English**

Community firmware for the SNOWSKY DISC, based on official **V2.57**, with DSP effects, online music, audio visualizations, on-device controls and USB thermal imaging.

Maintained by **Luxumwww**. This project is independent of FiiO. The Chinese term “官改” describes modifications based on official firmware. FiiO has not released or certified this project.

[Download DISI-021](https://github.com/Luxumwww/fiio-disc-mod-firmware/releases/latest) · [DISI-021 release notes in English](docs/DISI-021.en.md) · [Flashing guide in Chinese](docs/先看教程.pdf) · [Source and build notes in Chinese](SOURCE.md) · [Report an issue](https://github.com/Luxumwww/fiio-disc-mod-firmware/issues)

## Download and flash

Download **DISI-021.zip** from Releases, extract it completely and follow the included PDF guide. Use the firmware ZIP for flashing. GitHub's generated source archives and the community source ZIP provide development code.

Supported hardware is the **SNOWSKY DISC with an Ingenic X2000 and 256 MiB NAND**, using official V2.57 as the compatibility baseline.

| Launcher | Purpose |
| --- | --- |
| 01-安装驱动.bat | Install the USB flashing driver |
| 02-备份.bat | Back up the system and feature partitions, or all eight partitions. Read twice and compare before saving the backup ZIP |
| 03-刷入.bat | Verify files, prepare settings and open Cloner. Review the settings and click Start |
| 04-恢复备份.bat | Select your own backup and restore its partitions |

**Back up your player before flashing.** USB Boot / Cloner writes the main system and feature partitions, replacing their personal settings and accounts. Keep a separate copy of your backup privately. This package uses the USB flashing workflow. A two-partition backup cannot fully recover a damaged boot area or an erased NAND chip.

Images, file checksums and component consistency have been checked. Flashing the complete rebuilt public image onto hardware remains unverified. The flashing tool requires you to click Start.

## Stock features

The official system provides local microSD playback, touch controls, cover art and lyrics, 3.5 mm / 4.4 mm outputs, SBC/LDAC Bluetooth transmission and reception, USB DAC input, USB digital audio output, coaxial output, AirPlay, the stock equalizer and USER 1–10 slots. Some mode shortcuts are integrated into existing pages or pull-down menus.

Manufacturer specifications describe the base hardware and functions. Compatibility with individual formats, phones and external devices varies. See the [FiiO product introduction](https://www.fiio.com/newsinfo/1116375.html) and [DISC feature overview](https://fiio.jp/products/snowsky-disc).

## DISI-021 additions

- 2.4G Direct reception for system audio sent by a phone over Wi-Fi Direct.
- Cover-art backgrounds for Bluetooth reception and an updated Lissajous component.
- Matching Android **DISC Direct App 0.6.4** and **KernelSU module 0.6.13**, available from the release page.

System-audio capture checks the phone's audioserver and libaudioclient.so versions. The reference device is a vivo V2232A running Android 16. Other ROMs or models may need adaptation.

## DISI-02 improvements

| Area | Changes |
| --- | --- |
| Thermal imaging | Toolbox entry in Settings, live view, color palettes, aspect-preserving fullscreen, dedicated pull-down and corrected measurement crosshair. Currently supports **Hikvision 4117** only |
| Playback and library | Broader embedded-cover compatibility, folder exclusion, ReplayGain adjustment and peak protection |
| DSP | Haas stereo, StereoFX widening and warm coloration, on-device instance parameters, per-instance reset, SoXR VHQ downsampling and a Galactic3 activation fix |
| System UI | USB DAC home screen and actual PCM spectrum, display settings, Reduce White Point and less flicker during mode changes |
| Pull-down menus | USB DAC / Bluetooth button ordering, consistent spacing and fixes for collapse flicker, accidental ordering and stuck partial expansion |
| Visualizations | Lissajous orientation, stereo field, level and peak displays, original / post-effect signal selection, high-rate support and frame-rate improvements |
| Performance and connectivity | Less repeated polling, reading and drawing, EQ/DSP optimization, USB output reconnection and debug-mode switching |
| Development | Visible debug entry under Settings → System Settings → Debug, with access available through the menu |

DSP downsampling processes the project's DSP at the selected rate and then returns to the original output rate. The stock EQ keeps its original rate. CPU savings depend on the selected rate and effects.

## Features carried forward from DISI-01

### Effects, equalizer and phone control

- Concert-hall ambience, limiter, tube simulation, V8 reverb, PurestWarm3, Dragonfly reverb, Galactic3 and other effects.
- DSP enable controls, ordering and presets shared across local playback, Bluetooth reception, USB DAC and online audio.
- Independent effect instances, duplicates, parameter editing, bypass, ordering and removal, including soundstage, delay, de-essing, dynamic EQ, parametric EQ and filters.
- A companion Android control app uses BLE to adjust DSP and stock USER 1–10 EQ slots. Settings are saved and read back. Named presets can be stored on the player for use without the phone.
- A BLE control switch is available in Bluetooth settings. Install the BLE/DSP control app separately. The DISC Direct APK supplied with DISI-021 handles the wireless audio connection.

### Bluetooth, USB and audio visualizations

- LHDC V5 reception, left/right levels and format information, with improved LDAC/LHDC quality displays. Codec support and transmission capabilities depend on the installed implementation.
- Wi-Fi state management when entering Bluetooth reception to reduce interference on the shared 2.4 GHz antenna. Explicit manual Wi-Fi changes are respected.
- USB output from the local-playback pull-down and Bluetooth reception to an external USB DAC, with independent volume memories, switching protection, output details and manual reconnection.
- Lissajous, two-dimensional Fourier kaleidoscope, polar and radial Fourier spectrum views, with gesture switching, rotation and amplitude normalization in supported modes.
- USB DAC shortcuts for audio information, DSP, EQ, rotation and visualizations, with improved PCM/DoP information.

### Online music, caching and downloads

- Entries for NetEase Cloud Music, QQ Music and Kugou Music, including QR login, search and the favorites, playlists and recommendations exposed by each service.
- Dedicated playback page, cover art, lyrics, queue, playback modes, Pinyin input and next-track preloading. Playback can continue while the page is collapsed, with a pull-down card to return.
- Available quality selection and fallback, individual and batch downloads, confirmation, progress and available cover art, lyrics and tags.
- Platform-specific folders on the microSD card named 在线音频缓存 for caching and 流媒体下载 for downloads. Cache files use special extensions to keep them out of the local library.
- Availability and quality depend on service APIs, account permissions and network conditions. Membership and music rights are provided by the relevant services.

### System and everyday controls

- DSP/USB shortcuts in the local-playback pull-down, full-page scrolling, long-press editing and drag ordering, plus fixes for return navigation, status bars, overlays and animations.
- Up to 20 saved Wi-Fi networks, manual connection, password viewing and deletion.
- Personal-data backup and restore, multiple backups, internal/microSD storage information, module installation, updates and enable controls.
- Automatic time-sync recovery, multiple time sources, fallback DNS and RTC updates, while retaining the stock automatic-time setting.
- FPU computation, DPU composition, reduced background work and storage-write optimization.

The historical feature lists are available in Chinese for [DISI-01](docs/DISI-01-功能清单.txt) and [DISI-02](docs/DISI-02-新增功能.txt). Current features follow the retained implementation. Experimental work is documented separately.

## Current limitations

- Thermal imaging can occasionally reopen with a blank view. A complete host-side maximum/minimum/center temperature overlay is unfinished, and fullscreen cropping can hide some camera-provided text.
- The display remains at the stock **60 Hz**. The 74/80/90 Hz experiments were withdrawn. Visualization frame rates vary by workload.
- High sample rates combined with EQ or multiple DSP effects can still cause stutter or distortion. Performance with multiple effects has not been comprehensively validated.
- Compatibility issues with particular USB DACs may remain. The previously withdrawn USB DAC reception lifecycle experiment remains withdrawn.
- USB DoP/DSD combinations and long-term stability have not been comprehensively validated.

## Source code and current modules

The player currently uses **Host 1.3.264 / UI 1.10.264**. The [module and source index in Chinese](docs/播放器当前模块与源码.md) records the 25 installed components, functions, versions and build entry points. Source inputs for the host are frozen under firmware_dev/module-projects/disc-bt-meter/1.3.264. Phone source is under [phone-direct](phone-direct).

The DISI-021-community-source.zip release asset includes player and phone sources, startup scripts and experimental code. It also includes the matching Bluetooth cover 1.0.5 and Lissajous 1.0.11 sources. The source snapshot and build requirements are documented in the release notes.

## FM and Syncthing development

Both features are absent from DISI-021's applied functionality. Their development sources are published for further work.

- **FM** is blocked on obtaining valid digital audio from the module over PCM/I²S. Tuning and status readback work with some module firmware, and host clocks have been measured, but recoverable radio-program PCM has not been captured. Module routing or output initialization remains under investigation.
- **Syncthing** mode was withdrawn because memory, scanning/indexing and microSD writeback costs exceeded the project's performance requirements. Short-term improvements from resource-management changes did not establish acceptable sustained operation.

See [English release notes](docs/DISI-021.en.md), [FM sources](experimental/fm) and [Syncthing sources](experimental/syncthing). Detailed experimental records and module build notes are primarily in Chinese.

## Licensing and redistribution

Project-authored code, scripts and modifications that the project has the right to license use **GPL-3.0-only**. Preserve copyright and license information, provide corresponding source when required by the license, and identify modifications. See [LICENSE](LICENSE).

Project-authored documentation uses **CC BY 4.0**. Credit **Luxumwww**, link this repository and identify changes when redistributing it. See [LICENSE-DOCS.md](LICENSE-DOCS.md).

Stock programs, third-party code, libraries, algorithms and flashing tools retain their original licenses. Rights in FiiO trademarks, vendor programs and third-party resources remain with their owners. Scope and attribution are documented in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) and [SOURCE.md](SOURCE.md).
