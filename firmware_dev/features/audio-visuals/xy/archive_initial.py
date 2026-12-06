from pathlib import Path
import shutil,zipfile,hashlib,json
root=Path.cwd();features=root/'firmware_dev/features';p=features/'audio-visuals/xy';bt=features/'bluetooth-meter'
(p/'reports/user-feedback-1.0.0.json').write_text(json.dumps({'feedback':'滑动时卡在界面','diagnostic_page':68,'animating':0,'dragging':0,'corrected_request':'从右向左进入，向右返回','visual_acceptance':False,'next_fix':'prevent duplicate press/release loss and partial endpoints; reverse translation'},ensure_ascii=False,indent=2),encoding='utf-8')
for f in (p/'README.md',bt/'README-1.3.14补充.md'):
 with f.open('a',encoding='utf-8',newline='\n') as stream:stream.write('\n## 用户试用问题：1.0.0 / 蓝牙1.3.14 不作为通过版本\n\n用户反馈滑动后卡在中间，实测page68、animating0、dragging0；新覆盖层中途抢触摸导致重复按下/释放丢失，需修复。用户纠正为从右向左进入、向右返回；1.0.0方向与纠正后的需求不同。保留本版包/固定源码用于定位，后续1.0.1 / BT1.3.15修复，不自动回退。\n')
def sums(folder):
 (folder/'SHA256SUMS.txt').write_text(''.join(hashlib.sha256(f.read_bytes()).hexdigest()+'  '+f.relative_to(folder).as_posix()+'\n' for f in sorted(folder.rglob('*')) if f.is_file() and f.name!='SHA256SUMS.txt'),encoding='utf-8',newline='\n')
def archive(feature,id,version,name,report_dirs):
 release=root/'DISC-模块'/name/version;snap=root/'firmware_dev/module-projects'/id/version;assert not release.exists() and not snap.exists();release.mkdir(parents=True);snap.mkdir(parents=True)
 z=feature/'packages'/f'{id}-{version}.disc.zip';shutil.copy2(z,release/z.name);shutil.copytree(feature/'packages'/f'{id}-{version}-TF/DISC_MODULES',release/'TF卡安装包/DISC_MODULES')
 doc=feature/'README.md' if id=='disc-audio-xy' else feature/f'README-{version}补充.md';shutil.copy2(doc,release/'功能与安装说明.md');shutil.copy2(doc,snap/'二次开发说明.md')
 source=snap/'源码快照'
 for directory in (p,bt,features/'settings-debug',features/'hardware-accel/runtime-provider',features/'component-runtime'):
  for f in directory.iterdir():
   if f.is_file() and f.suffix in ('.h','.c','.py','.md'):
    target=source/f.relative_to(root);target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(f,target)
  if (directory/'module-source').exists():shutil.copytree(directory/'module-source',source/(directory/'module-source').relative_to(root))
 for name in ('runtime.sh','runtime-modules.sh','module-state.sh','mode-policy.sh'):
  f=features/'component-runtime/service'/name;target=source/f.relative_to(root);target.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(f,target)
 for directory in (p/'build',bt/'build',features/'settings-debug/build'):
  shutil.copytree(directory,snap/'构建产物'/directory.parent.name)
 for directory in report_dirs:
  shutil.copytree(directory,snap/'验证记录'/directory.name)
 sums(release);sums(snap)
 with zipfile.ZipFile(snap/f'工程快照-{version}.zip','w',zipfile.ZIP_DEFLATED) as z:
  for f in sorted(snap.rglob('*')):
   if f.is_file() and f.name!=f'工程快照-{version}.zip':z.write(f,f.relative_to(snap).as_posix())
 sums(snap);print(release)
reports=[p/'reports',max((bt/'reports').glob('install-*'),key=lambda x:x.name),bt/'reports/xy-native']
archive(p,'disc-audio-xy','1.0.0','李萨如图',reports);archive(bt,'disc-bt-meter','1.3.14','蓝牙左右声道电平条',reports)
