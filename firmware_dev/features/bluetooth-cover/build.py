from pathlib import Path
import hashlib,struct,shutil,subprocess,sys
HERE=Path(__file__).resolve().parent
F=HERE.parent
reference=F/'direct-wireless/native-integration/issue240'
original=(reference/'bluetoothd-stock').read_bytes()
h=struct.unpack_from('<16sHHIIIIIHHHHHH',original)
ph=[struct.unpack_from('<8I',original,h[5]+i*h[9]) for i in range(h[10])]
def offset(a):
 p=next(p for p in ph if p[0]==1 and p[2]<=a<a+16<=p[2]+p[4]);return p[1]+a-p[2]
addresses=(0x421720,0x4292e8,0x42409c,0x4240ac,0x4218ec,0x42192c,0x424130,0x4219b4,0x421884)
(HERE/'stock_guard.h').write_text('static const struct {unsigned address;unsigned char bytes[16];} cover_guards[]={\n'+''.join('{0x%x,{%s}},\n'%(a,','.join(str(x) for x in original[offset(a):offset(a)+16])) for a in addresses)+'};\n',encoding='utf-8')
vendor=HERE/'vendor/bluetooth';vendor.mkdir(parents=True,exist_ok=True)
for name in ('bluetooth.h','sdp.h','sdp_lib.h','l2cap.h'):shutil.copy2(reference/'bluez-source/lib'/name,vendor/name)
# The SDP header does not use HCI declarations; avoid an unused transitive SDK.
p=vendor/'sdp_lib.h';p.write_text(p.read_text().replace('#include <bluetooth/hci.h>','/* HCI inquiry is unused by this SDP-only client. */').replace('int sdp_general_inquiry(inquiry_info *ii, int dev_num, int duration, uint8_t *found);','/* General HCI inquiry prototype omitted with the unused HCI include. */'),encoding='utf-8')
out=HERE/'build';out.mkdir(exist_ok=True)
def wsl(p):return '/mnt/'+p.drive[0].lower()+str(p)[2:].replace('\\','/')
base='/root/disc-official-component-base-20261004-r1/base'
inc='/root/disc-accel-research-20261006/toolchain/mips-linux-gnu/libc/usr/include'
cmd=['clang','--target=mipsel-linux-gnu','-march=mips32r2','-mabi=32','-mhard-float','-mfp64','-mnan=2008','-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation','-fno-builtin','-fPIC','-shared','-nostdlib','-fuse-ld=lld','-isystem',inc,'-I'+wsl(HERE/'vendor'),'-L'+base+'/lib','-L'+base+'/usr/lib',wsl(HERE/'cover_plugin.c'),'-Wl,-l:libglib-2.0.so.0,-l:libbluetooth.so.3,-l:libpthread.so.0,-l:libc.so.6,-l:libgcc_s.so.1,--no-undefined,-z,noexecstack','-o',wsl(out/'disc-cover.so')]
import shlex
subprocess.run(['wsl','-d','LDAC-WSL','--','sh','-lc',shlex.join(cmd)],check=True)
before=b'/usr/lib/bluetooth/plugins\0';after=b'/tmp/disc-bt-cover-plugins\0'
assert original.count(before)==1 and len(before)==len(after)
patched=original.replace(before,after)
(out/'bluetoothd-cover').write_bytes(patched)
print('plugin',hashlib.sha256((out/'disc-cover.so').read_bytes()).hexdigest())
print('stock',hashlib.sha256(original).hexdigest())
print('patched',hashlib.sha256(patched).hexdigest())
