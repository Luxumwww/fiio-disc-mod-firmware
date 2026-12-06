from pathlib import Path
import json
p=Path('firmware_dev/features/audio-visuals/xy');bt=Path('firmware_dev/features/bluetooth-meter')
doc='''# 李萨如图 / 示波器 XY 页面 1.0.0

当前新增独立通用绘图模块 disc-audio-xy 1.0.0，蓝牙宿主升级1.3.14 / UI1.10.14，原 disc-hwaccel 1.0.0 保持不变。模块页名称“李萨如图”；图像算法和音频来源分离，未来可接纯音、其他音频模式，不把蓝牙地址写入通用绘图库。

## 使用

蓝牙接收页连接手机播放：右滑进入李萨如页，新页从屏幕左侧进入，原主界面向右平移；左滑返回主界面。拖动超过40px且以水平方向为主才启动，松手距离达到85px或足够快的45px滑动完成切换，否则平移回起始页；松手后220ms平滑补完。右滑替换该页原厂左边缘导航，关闭李萨如模块时恢复原导航。原播放/前后曲按钮、下拉菜单和USB路由不新增音频消费者。

图形X=左声道，Y=右声道（图形向上为正），同一时刻样本配对；单声道复制到两轴。暗色网格、青绿色抗锯齿轨迹、短余辉。共享自动增益作用于两轴，以改善小信号显示；是显示缩放，不改变播放音量/PCM，不是固定电压刻度示波器。暂停/无新样本后轨迹逐渐消退。

## 架构与复用

visual_api.h ABI1只接收最多1024对signed16归一化PCM、采样率及单调时间戳。renderer xy.c不读取/proc、不知道mq_ui/mq_player地址、不创建LVGL对象、不打开ALSA。蓝牙适配xy_page.h负责原播放器有界只读采样、32位容器高16位转换、手势与页面；采样通过原电平读取的同一个环形缓冲，不另开音频设备、FIFO或线程。未来模式自行提供同一时刻的L/R样本并调用该API，不复制蓝牙采样地址。

电平和XY由同一页面宿主管理DPU租约，按页面内容切换。XY把通用逻辑画布旋转180度写入共享图层；回到电平页清理各图层缓冲并恢复原电平资产，避免留下全屏不透明XY图。硬件映射仍由独立disc-hwaccel负责，fb1页内1024偏移保留。模块页关闭硬件组件时使用原LVGL软件显示，软件路径目标约30fps；硬件路径沿用16ms调度目标，不承诺实屏稳定60fps。DPU做合成、翻页，轨迹栅格化仍由CPU完成。

页面在原BT根屏幕内用独立容器承载；动画用主页面的短时显示快照与新画布水平平移，主界面片段在约220ms过渡期间冻结，音频继续播放。不切换系统音频模式。主页面快照只在用户进入时取一次，不是调试频繁截屏。下拉遮挡、切换音频模式、关闭模块或息屏时结束XY页面，释放/交还绘图使用权。

原电平图形资产与采样入口仍在蓝牙工程，已和共享DPU调用分开；跨模式复用时继续把它的音频来源换成该模式适配，并复用图块/平滑/公共显示组件。本次没有把电平再单独发布新插件，不宣称已接入纯音页面。

## 构建及初步验证

通用renderer clang MIPS32r2/o32/hardfloat FP64/nan2008编译通过，12700字节，运行静态画布约1.6MB，加上宿主主页面快照约0.5MB，没有新常驻进程/线程/内核驱动。DSP/FFT和FPU/MSA算法不在本功能范围内。

实际xy.c在宿主编译后的接口测试：同相斜线、反相另一方向斜线、90度相移圆形通过；左右配对、平移0/180/360端点和中间像素、暂停余辉消退、ABI错误及超大输入拒绝通过。reports内三份PNG来自真实栅格函数输出，不是真机截图。

真机安装 reports/install-*，安装前后启动编号同8e81a11f-6222-492b-b227-0526c70271e8，原监督程序重载UI/player，未整机重启或版本回退。BTcurrent1.3.14/previous1.3.13；未引用1.3.11经SHA检查移retired保留。原1.3.13及以前包/工程均未覆盖。初始主界面准备成功，进入/返回及播放性能以之后验证记录为准，不将模块注册成功等同所有手势已验收。

## 安装、恢复与二次开发

独立包DISC-模块/李萨如图/1.0.0，配套蓝牙宿主DISC-模块/蓝牙左右声道电平条/1.3.14；DPU共享包仍是DISC-模块/硬件加速组件/1.0.0。恢复到r16后通过现有管理器安装并启用对应包，TF包的DISC_MODULES合并到卡根目录，从原模块页加载。仅支持核对过的V2.57 / API6；没有兼容宿主时只装绘图库不会自动注入原界面。

源码firmware_dev/features/audio-visuals/xy；蓝牙适配firmware_dev/features/bluetooth-meter/xy_page.h、xy_binding.h；可信装载settings-debug/xy_bridge.h。WSL LDAC-WSL运行bluetooth-meter/build.py，按共享DPU→XY→BT→UI宿主顺序构建。目标库/root/disc-official-component-base-20261004-r1/base。分别运行xy/package_module.py和bluetooth-meter/package_module.py产生新版本，已有版本包禁止覆盖。已有回调库保持映射到UI退出，禁止dlclose热卸载。后续改变API需升ABI/版本并更新宿主嵌入指纹。
'''
(p/'README.md').write_text(doc,encoding='utf-8',newline='\n');(bt/'README-1.3.14补充.md').write_text(doc,encoding='utf-8',newline='\n')
print('architecture / mode reuse / current verification boundaries documented')
