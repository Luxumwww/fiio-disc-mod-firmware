from pathlib import Path
import shutil
from PIL import Image, ImageDraw, ImageFont

root=Path.cwd(); features=root/'firmware_dev/features'; p=features/'audio-visuals/xy'; bt=features/'bluetooth-meter'; hw=features/'hardware-accel/runtime-provider'
# Preserve the already-installed fullscreen build before changing its source.
doc='''# 全屏李萨如图 1.0.2 / 蓝牙宿主 1.3.16

360×360画布铺满圆屏，无标题、说明、返回提示或方框边界，只保留淡网格、十字轴、横轴右端X和纵轴顶端Y。左滑进入、右滑返回，沿用跟手和平移补完。图形同时间左右PCM配对，两轴共用显示增益；不修改音频。绘图库与蓝牙音源/手势适配分离，未来其他模式可复用ABI1，当前只接入蓝牙。

配套硬件组件1.0.1修复冷启动后驱动选择不同Framebuffer物理地址导致加速被拒绝的问题，改用运行时相对地址及大小/步幅校验，继续加页内映射偏移；不加载内核驱动。轨迹计算/栅格化仍由CPU执行，DPU负责显示合成，无额外线程或音频消费者。

已构建并安装，模块运行、DPU active=1/failed=0。安装前后启动编号75db7298-3a6a-4a47-b3cb-844cf7699885一致；只重载原UI/player。此前用户明确自行重启，不能算此次安装重启。真实绘图库相位/方向/余辉/输入边界测试通过，最终视觉用户验收未完成即收到新要求：XY再靠边、网格更密、轨迹不越圆屏。1.0.2/1.3.16保留为中间版本。

安装须配套独立XY模块、兼容蓝牙宿主和硬件组件；TF包DISC_MODULES合并卡根目录，经已有模块页加载。只支持已核对V2.57/API6。源码位于firmware_dev/features/audio-visuals/xy、bluetooth-meter、settings-debug及hardware-accel/runtime-provider；WSL LDAC-WSL运行bluetooth-meter/build.py，再分别打包，已有ZIP不得覆盖。升级改变绘图库须重建UI宿主指纹并受控重载，不能dlclose仍有回调的库。没有自动版本回退。
'''
(p/'README.md').write_text(doc,encoding='utf-8');(bt/'README-1.3.16补充.md').write_text(doc,encoding='utf-8')
old=(hw/'README.md').read_text(encoding='utf-8')
new='''# 硬件加速组件 1.0.1

本版保持原ABI1页面级独占DPU租约，修复冷启动时Framebuffer绝对地址变化：读取fb0/fb1驱动实际地址，校验两者相距2073600字节、每层长度1555200/步幅1440及已核对图层配置，按实际页内偏移映射。不使用固定物理地址或/dev/mem写入，原拥有配置/回调恢复逻辑保留。绘图库和宿主升级必须重建精确库指纹。

用户自行重启后，旧1.0.0安全拒绝从07800000/079fa400移动到05000000/051fa400的地址布局，XY退到软件显示；1.0.1安装后active=1、failed=0、owner=disc-bt-meter/page，启动编号未改变。包和固定源码独立保存，不覆盖1.0.0。兼容本次UI1.10.16及后续重建指纹的宿主，未来模式仍需自己的消费者适配。

以下为1.0.0设计及历史验收，性能数字仅属于当时电平页面，不代表新XY页面：

'''+old
(hw/'README.md').write_text(new,encoding='utf-8')
helper=(p/'archive_fix.py').read_text(encoding='utf-8').split('\nreports=')[0]
helper=helper.replace("id=='disc-audio-xy'","id in ('disc-audio-xy','disc-hwaccel')").replace("features/'settings-debug/build')","features/'settings-debug/build',features/'hardware-accel/runtime-provider/build')")
namespace={};exec(compile(helper,'archive_helpers','exec'),namespace)
reports=[p/'reports',max((bt/'reports').glob('install-*'),key=lambda x:x.name),bt/'reports/xy-native']
for feature,id,ver,name in ((p,'disc-audio-xy','1.0.2','李萨如图'),(bt,'disc-bt-meter','1.3.16','蓝牙左右声道电平条'),(hw,'disc-hwaccel','1.0.1','硬件加速组件')):
 namespace['archive'](feature,id,ver,name,reports)

lines=['typedef struct {unsigned x,y,w,h,rgb;const unsigned char *alpha;} Label;'];desc=[]
for i,(text,x,y) in enumerate((('X',342,173),('Y',175,7))):
 font=ImageFont.truetype('C:/Windows/Fonts/segoeui.ttf',14);box=font.getbbox(text);w=box[2]-box[0]+2;h=box[3]-box[1]+2;im=Image.new('L',(w,h));ImageDraw.Draw(im).text((1-box[0],1-box[1]),text,font=font,fill=255)
 lines.append('static const unsigned char label%d[]={%s};'%(i,','.join(map(str,im.tobytes()))));desc.append('{%d,%d,%d,%d,0x91afb3,label%d}'%(x,y,w,h,i))
lines.append('static const Label labels[]={'+','.join(desc)+'};');(p/'labels.h').write_text('\n'.join(lines)+'\n',encoding='utf-8',newline='\n')
for directory in (bt,):
 for f in list(directory.glob('*.py'))+[directory/'meter.c',directory/'module-source/bootstrap.sh']:
  if f.name in ('build.py','package_module.py','install.py','meter.c','bootstrap.sh'):
   s=f.read_text(encoding='utf-8').replace('1.3.16','1.3.17').replace('1.10.16','1.10.17').replace('disc-audio-xy@1.0.2','disc-audio-xy@1.0.3');f.write_text(s,encoding='utf-8',newline='\n')
for name in ('build.py','package_module.py'):
 f=p/name;f.write_text(f.read_text(encoding='utf-8').replace('1.0.2','1.0.3'),encoding='utf-8',newline='\n')
f=p/'module-source/README.txt';f.write_text(f.read_text(encoding='utf-8').replace('1.3.16','1.3.17')+'30px grid, X/Y 4px closer to rim, shared stereo radial gain ceiling keeps all trace pixels inside round screen without per-axis clipping.\n',encoding='utf-8',newline='\n')
print('archived fullscreen intermediates; edge revision versioned')
