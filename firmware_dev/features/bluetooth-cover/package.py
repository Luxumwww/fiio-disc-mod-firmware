from pathlib import Path
import shutil,sys
H=Path(__file__).resolve().parent
out=H/'build';stage=out/'stage';stage.mkdir(exist_ok=True)
for name in ('disc-cover.so','bluetoothd-cover'):shutil.copy2(out/name,stage/name)
shutil.copy2(H/'entry.sh',stage/'entry.sh')
sys.path.insert(0,str(H.parent/'component-runtime'));import package
package.build(stage,out/'DISC-Bluetooth-Cover-1.0.5.disc.zip','disc-bt-cover','1.0.5','entry.sh','service')
print(out/'DISC-Bluetooth-Cover-1.0.5.disc.zip')
