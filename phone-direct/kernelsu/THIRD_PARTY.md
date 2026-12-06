# System audio capture attribution

The Vivo-compatible AudioRecord initialization in capture/com/disc/capture/SystemCapture.java is adapted from Genymobile/scrcpy, server/src/main/java/com/genymobile/scrcpy/Workarounds.java (createAudioRecord), consulted 2026-11-16.

Upstream: https://github.com/Genymobile/scrcpy
Source: https://github.com/Genymobile/scrcpy/blob/master/server/src/main/java/com/genymobile/scrcpy/Workarounds.java
License: Apache License 2.0, included as LICENSE-scrcpy.txt.
Copyright (C) 2018-2026 Genymobile and contributors.

This project adapts the reflection initialization for Android 14+ and adds its own loopback transport/lifecycle. The phone probe confirmed REMOTE_SUBMIX (8), 48000 Hz, PCM16, stereo. No microphone input, upsampling, or system policy XML changes are used.
