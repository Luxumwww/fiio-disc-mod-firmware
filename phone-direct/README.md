# DISC 直连手机源码

配套 App 0.6.4 和 KernelSU 模块 0.6.13。

| 目录 | 功能 |
| --- | --- |
| android-app | App 界面、Wi-Fi Direct 与媒体服务 |
| dwp2 | PCM 协议与手机发送端 |
| tap | 系统音轨取音、Frida 注入和已验证 ROM ABI |
| capture | 系统 AudioRecord 助手 |
| media | 媒体按键、曲目信息和封面 |
| pairing | Android 配对批准助手 |
| kernelsu | 发布模块中的脚本、C 源码、属性与许可 |

App 构建入口为 android-app/build.py。设置 ANDROID_HOME、JAVA_HOME，需要 SDK Platform 36 和 Build Tools 36.0.0。自建 APK 采用构建者自己的签名。

build_dwp2.py、build_capture.py、build_media.py、build_module.py 为历史构建入口，默认工具路径需按本机环境修改。模块构建原先复用 build/dwp2-phone-arm64，修改发送端后先调用 build_dwp2.py 中 build_phone()。build_pair_approver_record.py 保存 0.6.12 配对助手构建记录，原版本目录布局需按当前源码位置调整，生成的 pair-approver.jar 参与 0.6.13 模块打包。

构建依赖 frida-inject 17.22.2 Android arm64，放到 kernelsu。已发布模块中该文件的 SHA-256 为 eb50c727a6b8e1c61d48e68167a3ef493341383c09655a573663eebee851d6d3。上游 https://github.com/frida/frida/releases/tag/17.22.2 。

dwp2 中历史接收端作协议参考。播放器的 DISI-021 实际接收端源码位于 firmware_dev/module-projects/disc-bt-meter/1.3.264/source/firmware_dev/features/direct-wireless/dwp2。

系统取音 ABI 针对 vivo V2232A / Android 16，其他 ROM 需适配。本次整理未重新编译手机安装包。

演示音频 assets/sample.wav 由构建者自行准备。源码包包含程序与构建输入，示例音频可选。
