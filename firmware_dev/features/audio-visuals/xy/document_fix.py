from pathlib import Path
p=Path('firmware_dev/features/audio-visuals/xy');bt=Path('firmware_dev/features/bluetooth-meter')
doc='''# 李萨如图 1.0.1 / 蓝牙接入 1.3.15

当前独立模块disc-audio-xy1.0.1，蓝牙宿主1.3.15 / UI1.10.15，原共享DPU组件disc-hwaccel1.0.0保持不变。模块管理器显示“李萨如图”。主界面从右往左滑（左滑）进入，往右滑返回；新页从右侧进入，主界面向左平移，支持跟手拖动和220ms平滑补完。

本版修复首次1.0.0 / 蓝牙1.3.14停在半页问题：真实状态page68、animating0、dragging0，用户反馈卡住。中途覆盖层不抢主页面拖动，重复按下不能覆盖原起点，释放丢失也会完成/取消；松手只能停0或360，异常闲置半页会自动完成或取消。旧1.0.0/1.3.14包和固定工程已保存为未通过历史版本，不自动回退。方向按用户后来纠正的“从右往左进入”调整，页底显示“右滑返回 →”。

## 图形与复用

X=左声道，Y=右声道（屏幕向上为正），同一时刻PCM样本配对，单声道复制到两轴。暗色网格、青绿色抗锯齿轨迹、短余辉。两轴共用同一个自动显示增益，不改变播放音量、PCM或立体声相位；不作为固定电压刻度测量仪。暂停/没有新样本后轨迹逐渐消退。当前采样来自原播放器已核对环形缓冲，不宣称最终DAC模拟输出或EQ后信号已核验。

renderer xy.c只接收最多1024对signed16归一化PCM、采样率和单调时间戳，不知道蓝牙状态/原厂地址，不读/proc、不创建LVGL、不打开ALSA。visual_api.h ABI1支持普通左侧/右侧进入的图像合成（DISC_XY_FROM_RIGHT标志）。未来纯音等模式只需自己的音频来源和页面手势适配，复用同一绘图库/资产；本次没有接入其他模式。

蓝牙宿主xy_page.h提供有界只读采样、16/32位容器转换、手势和页面。960对连续L/R与电平来自同一环形缓冲，只进行一次读取；XY可见时跳过电平RMS和条形更新。没有第二个音频消费者、后台线程或播放器写入。电平显示仍在原蓝牙模块，但采样/画图/公共DPU调用已经分开；后续跨模式复用图块/平滑时换该模式音频适配，不照搬蓝牙地址。

两页由一个宿主管理共享DPU租约，XY画布转180度后写共享图层；返回主页面清理各缓冲内容，再绘制原电平，避免全屏不透明XY残留。硬件组件仍处理fb1映射1024偏移、原flush/翻页/脏区同步。轨迹栅格化在CPU执行，DPU负责显示合成，不宣称GPU执行全部轨迹运算、FFT/DSP或稳定实屏60fps。硬件目标16ms；关闭硬件组件时约30fps软件显示。新增绘图库约12844字节，静态画布约1.6MB，宿主主页面快照约0.5MB。

独立页面容器在BT根屏幕内承载，不改变系统音频模式。进入时仅取一次主页面显示快照，约220ms过渡中主页面片段冻结，音频继续播放；这不是调试频繁截屏。下拉遮挡、切音频模式、关闭模块和息屏时结束XY。该页右滑覆盖原厂边缘导航；关闭李萨如模块后恢复原导航。

## 验证与版本

MIPS32r2/o32/hardfloat FP64/nan2008构建通过，无可执行栈。真实xy.c接口测试通过：同相/反相斜线、90度相移圆形、左右同时配对、0/180/360平移、右侧进入的方向、暂停余辉消退、ABI错误及超大输入拒绝。真实swipe.h回归：左滑进入、右滑返回、重复按下保留起点、PRESS_LOST完成/取消、迟到release忽略、错误方向/竖向不触发。本版最终真机用户反馈和占用读数另存验证记录，不把离线测试等同全部实屏验收。

安装报告bluetooth-meter/reports/install-20261006-135931；备份/usr/data/disc-runtime/bt-before-3326-11607。前后boot_id同8e81a11f-6222-492b-b227-0526c70271e8，仅原监督程序重载UI/player，没有整机重启/版本回退。BT current1.3.15/previous1.3.14，XYcurrent1.0.1/previous1.0.0；未引用BT1.3.12校验后移retired保留，1.3.13仍保留。旧包/固定源码不覆盖，版本回退由用户决定。

## 安装与二次开发

发行包DISC-模块/李萨如图/1.0.1；配套蓝牙左右声道电平条/1.3.15；共享硬件加速组件仍1.0.0。恢复到r16后由现有管理器安装并启用，TF包的DISC_MODULES合并到卡根目录，从原模块页加载。只支持核对V2.57 / API6；单装绘图库而缺兼容宿主不会自动修改原UI。

源码firmware_dev/features/audio-visuals/xy；蓝牙绑定xy_page.h / xy_binding.h；可信装载settings-debug/xy_bridge.h。WSL LDAC-WSL运行bluetooth-meter/build.py，顺序DPU→XY→BT→UI；目标库/root/disc-official-component-base-20261004-r1/base。分别运行xy/package_module.py与bluetooth-meter/package_module.py，发布须升版本且不能覆盖已有ZIP。库保持映射直到UI退出，不dlclose回调库；升级需重建宿主库指纹并受控UI重载。FPU/MSA独立算法和新音频DSP不在本版范围内。
'''
(p/'README.md').write_text(doc,encoding='utf-8',newline='\n');(bt/'README-1.3.15补充.md').write_text(doc,encoding='utf-8',newline='\n')
f=p/'test_renderer.py';s=f.read_text(encoding='utf-8').replace("reset();feed(C.addressof(pairs),1025,48000,1000);tick(1000)","reset();feed(C.addressof(pairs),1025,48000,1000);tick(1000)\ngetstats=C.CFUNCTYPE(None,C.POINTER(C.c_uint),C.POINTER(C.c_uint),C.POINTER(C.c_uint),C.c_uint)(api.stats);n=C.c_uint();rate=C.c_uint();age=C.c_uint();getstats(C.byref(n),C.byref(rate),C.byref(age),1000);assert n.value==0 and rate.value==0")
f.write_text(s,encoding='utf-8',newline='\n');print('final version notes prepared')
