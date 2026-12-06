from pathlib import Path
import json
root=Path.cwd();features=root/'firmware_dev/features';p=features/'audio-visuals/xy';bt=features/'bluetooth-meter'
doc='''# 全屏李萨如图 1.0.3 / 蓝牙宿主 1.3.17

独立模块disc-audio-xy1.0.3，配套蓝牙1.3.17/UI1.10.17和DPU组件disc-hwaccel1.0.1。主界面左滑进入、右滑返回，横向跟手平移和220ms补完，沿用已修复重复按下/释放丢失/半页终点的手势。原XY1.0.0/蓝牙1.3.14卡半页历史版本保留，不能作为已验收版本。

## 用户最新界面要求

画布360×360铺满圆屏，无标题、声道说明、返回提示、矩形边框。只保留淡色网格、十字轴、横轴右端X和纵轴顶端Y。网格间距由45px改30px，X/Y较全屏初版向外移4px。青绿色抗锯齿轨迹、短余辉保留。

每个采样块计算所有成对L/R样本的最大半径，两轴及所有样本用同一个线性显示比例，最大轨迹半径约170px，留出抗锯齿余量。显示比例缓慢追踪幅度，突增时立即限制共同显示比例，整条图形完整落在圆屏内。没有逐点径向压缩、逐轴削峰，不修改PCM、播放音量或音频动态。原-32768/+32767和相关双声道最大值仍完整参与图形；这是自动缩放显示，不是固定电压刻度示波器。

## 复用和性能边界

X=左声道、Y=右声道向上为正，同时间PCM配对，单声道复制两轴。宿主只读原播放器环形缓冲，960对连续样本，S16直接使用/S32高16位归一化；没有新ALSA流或第二消费者。XY可见时跳过电平RMS和条形更新，暂停/无新输入后消退余辉。未证明该缓冲是最终DAC/EQ后的信号。

xy.c与visual_api.h ABI1独立于蓝牙、原厂地址和LVGL；宿主提供音源、手势和页面生命周期。未来纯音/其他模式可接同一绘图库，当前只接蓝牙。绘图库8232字节，三张BGRA画布约1.55MB、余辉约130KB，宿主主页面快照约0.5MB。没有新线程/常驻进程。

两页共用disc-bt-meter/page的单个DPU租约，不分别抢图层。切回主页面清理每个三缓冲内容后重新绘制电平。画布计算/栅格化仍在CPU，DPU负责显示合成。目标间隔16ms，不宣称实屏稳定60fps；软件回退保留。下拉遮挡/模式切换/息屏/禁用模块结束XY。进入时只取一次主页面快照用于约220ms过渡，音频继续播放。

硬件组件1.0.1从驱动读取实际fb0/fb1地址，保留尺寸、步幅、相对偏移、图层配置与库指纹校验，解决用户重启后内存位置变化造成旧组件拒绝加速的问题。fb1页内偏移必须计算后加入；不安装内核模块或直接写物理地址。

## 验证与安装

实际xy.c测试通过同相/反相斜线、90度相移圆、左右同步、两方向0/180/360平移、暂停消退、错误ABI和超大输入拒绝。本次新增满幅同相/反相、非对称双声道、从小信号骤增满幅；所有高亮轨迹最大半径169.706～170.106px且斜线保持原形，无出屏。手势代码未再修改，原生产swipe.h回归记录保留。

MIPS32r2/o32/hardfloat FP64/nan2008构建通过，无可执行栈。设备安装记录reports/install-20261006-141456及XY reports内最新install目录；本次前后boot_id均4c06086e-492c-4320-bb10-22d0c0061efb，仅原监督程序重载UI/player，模块running、DPU active1/failed0。实屏最终体验和播放占用需看另存记录，不把离线绘图或安装状态视为用户验收。

此前用户明确自行重启后启动编号为75db7298-3a6a-4a47-b3cb-844cf7699885；1.0.2/1.3.16安装前后同号。1.0.3安装前已变为4c06086e-492c-4320-bb10-22d0c0061efb，该间隔是否手动重启尚待用户回答；不得把两次安装间的变化写成此次安装重启。安装前旧1.0.2页面实际page360、960点/96k、feeds54、hardware1，证实动态地址组件在另一次启动也能工作。

旧包和固定工程不覆盖；设备仅将不被current/previous引用的蓝牙1.3.14与XY1.0.0校验后移到retired保留，没有删除、版本回退或整机重启指令。用户决定何时回退。

## 包和二次开发

发行包DISC-模块/李萨如图/1.0.3、蓝牙左右声道电平条/1.3.17和硬件加速组件/1.0.1。恢复V2.57/r16后安装并启用三包，TF包内DISC_MODULES合并到卡根目录，经原模块页加载。只装XY/硬件组件缺兼容UI宿主不会自动改原UI。

工程firmware_dev/features/audio-visuals/xy；宿主bluetooth-meter/xy_page.h、xy_binding.h、dpu_meter.h；可信装载settings-debug/xy_bridge.h、hw_bridge.h。WSL LDAC-WSL运行bluetooth-meter/build.py，顺序provider→XY→BT→UI，再分别运行package_module.py。已有ZIP不能覆盖，升级绘图库/组件需重建宿主精确指纹并受控重载。库保持映射直至UI退出，不dlclose有活回调的库。迁移/安装/归档脚本是一次性记录，不盲目重跑。
'''
doc=doc.replace('该间隔是否手动重启尚待用户回答','用户反馈安装后会自动重启，不能算用户手动重启，安装窗口一致不能排除延迟重启')
doc+='\n## 随后用户报告的已知问题（待下一版修复）\n\nXY下拉后退回主页面、XY音量窗口被遮挡、主页面退出蓝牙手势失效；USB音量调节无效及输出切换需要重连。用户要求XY标记再向外4～5px。1.0.3/1.3.17不是通过最终体验验收的版本，包和源码作为历史状态保留，不自动回退。\n'
(p/'README.md').write_text(doc,encoding='utf-8');(bt/'README-1.3.17补充.md').write_text(doc,encoding='utf-8')
index=root/'DISC-模块/模块清单.md';s=index.read_text(encoding='utf-8')
s=s.replace('| disc-bt-meter | 1.3.15 |','| disc-bt-meter | 1.3.17 |').replace('[蓝牙左右声道电平条/1.3.15](蓝牙左右声道电平条/1.3.15/功能与安装说明.md)','[蓝牙左右声道电平条/1.3.17](蓝牙左右声道电平条/1.3.17/功能与安装说明.md)')
s=s.replace('| disc-hwaccel | 1.0.0 |','| disc-hwaccel | 1.0.1 |').replace('[硬件加速组件/1.0.0](硬件加速组件/1.0.0/功能与安装说明.md)','[硬件加速组件/1.0.1](硬件加速组件/1.0.1/功能与安装说明.md)')
s=s.replace('| disc-audio-xy | 1.0.1 |','| disc-audio-xy | 1.0.3 |').replace('兼容UI宿主1.10.15 |','兼容UI宿主1.10.17 |').replace('[李萨如图/1.0.1](李萨如图/1.0.1/功能与安装说明.md)','[李萨如图/1.0.3](李萨如图/1.0.3/功能与安装说明.md)')
s=s.replace('|\n\n| 独立DPU','|\n| 独立DPU').replace('|\n\n| 通用立体声','|\n| 通用立体声');index.write_text(s,encoding='utf-8')
note='''

## 2026-10-06 全屏XY显示与冷启动DPU修复

最新已安装disc-audio-xy1.0.3 + 蓝牙1.3.17/UI1.10.17 + disc-hwaccel1.0.1。左滑进入/右滑返回，360全屏，无文本/矩形框，只有十字端X/Y；标记向外4px、网格30px。共同线性显示比例将完整XY图形落在圆屏内，非音频压缩、不逐轴削峰；满幅/突增信号最大轨迹半径约170px，实际绘图库测试通过。最新实屏体验反馈待补充，不自动回退。

用户自行重启后旧provider绝对地址校验拒绝加速；1.0.1改读驱动实际fb地址并严格校验相对偏移/大小/步幅、按页内偏移映射。旧全屏1.0.2/BT16在后续启动已读到page360、960点/96k、feeds54/hardware1。新安装前后boot4c06086e-492c-4320-bb10-22d0c0061efb相同，active1/failed0；两次安装之间boot变化是否手动尚待答复，无整机重启指令。

包保存DISC-模块/李萨如图/1.0.3、蓝牙左右声道电平条/1.3.17、硬件加速组件/1.0.1，固定工程firmware_dev/module-projects/disc-audio-xy/1.0.3、disc-bt-meter/1.3.17、disc-hwaccel/1.0.1；中间1.0.2/BT16包和当时固定源码也保存。日常工程和说明firmware_dev/features/audio-visuals/xy/README.md。通用绘图库/模式宿主/页面DPU组件分开，未来模式只补其音源及手势适配，禁止照搬蓝牙地址。DPU仅显示合成，轨迹仍CPU运算，无新DSP/内核驱动/线程。
'''
note=note.replace('两次安装之间boot变化是否手动尚待答复','用户反馈安装后会自动重启，非手动；安装窗口同号不排除延迟重启')
note+='\n随后用户报告：XY下拉重置页面、音量弹窗遮挡、主页面退出手势失效、USB音量无效与切换重连，及标记再外移4～5px。下一版继续修复，本版不能写作已通过实屏验收。\n'
for f in (index,root/'DISC-模块/工程保存与二次开发索引.md',root/'ADB系统功能注入交接.md',root/'ADB系统功能注入交接-增量-20261005.md'):
 with f.open('a',encoding='utf-8') as stream:stream.write(note)
# Archive after any final user feedback/status/performance report has been added.
helper=(p/'archive_fix.py').read_text(encoding='utf-8').split('\nreports=')[0]
helper=helper.replace("id=='disc-audio-xy'","id in ('disc-audio-xy','disc-hwaccel')").replace("features/'settings-debug/build')","features/'settings-debug/build',features/'hardware-accel/runtime-provider/build')")
namespace={};exec(compile(helper,'archive_helpers','exec'),namespace)
reports=[p/'reports',max((bt/'reports').glob('install-*'),key=lambda x:x.name),bt/'reports/xy-native']
namespace['archive'](p,'disc-audio-xy','1.0.3','李萨如图',reports);namespace['archive'](bt,'disc-bt-meter','1.3.17','蓝牙左右声道电平条',reports)
print('final packages/source snapshots and handoff indexes saved')
