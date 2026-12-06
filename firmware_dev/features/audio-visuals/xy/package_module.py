from pathlib import Path
import hashlib,json,shutil,sys
p=Path(__file__).resolve().parent;sys.path.insert(0,str(p.parents[1]/'component-runtime'))
import package,tf_package
shutil.copy2(p/'build/libdisc-audio-xy.so',p/'module-source/libdisc-audio-xy.so')
z=p/'packages/disc-audio-xy-1.0.6.disc.zip';assert not z.exists()
package.build(p/'module-source',z,'disc-audio-xy','1.0.6','entry.sh','service',bases=(257,))
tf_package.export(z,p/'packages/disc-audio-xy-1.0.6-TF',storage='nand',startup=True)
(p/'build/package.json').write_text(json.dumps({'sha256':hashlib.sha256(z.read_bytes()).hexdigest(),'archive':str(z)},indent=2)+'\n');print(z)
