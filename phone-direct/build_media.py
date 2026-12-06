from pathlib import Path
import os,subprocess,zipfile
H=Path(__file__).resolve().parent
sdk=Path(os.environ.get('ANDROID_HOME',r'D:\Android\Sdk'))
java=Path(os.environ.get('JAVA_HOME',r'C:\Program Files\Java\jdk-25'))/'bin'
out=H/'build/media';out.mkdir(parents=True,exist_ok=True)
classes=out/'classes';classes.mkdir(exist_ok=True)
lib=sdk/'platforms/android-36/android.jar'
subprocess.run([str(java/'javac.exe'),'--release','8','-encoding','UTF-8','-classpath',str(lib),'-d',str(classes),*map(str,(H/'media').rglob('*.java'))],check=True)
jar=out/'classes.jar'
with zipfile.ZipFile(jar,'w') as z:
 for p in classes.rglob('*.class'):z.write(p,p.relative_to(classes).as_posix())
env=dict(os.environ);env['PATH']=str(java)+os.pathsep+env['PATH']
dex=out/'dex';dex.mkdir(exist_ok=True)
subprocess.run([str(sdk/'build-tools/36.0.0/d8.bat'),'--lib',str(lib),'--min-api','26','--output',str(dex),str(jar)],check=True,env=env)
with zipfile.ZipFile(H/'kernelsu/media-bridge.jar','w') as z:z.write(dex/'classes.dex','classes.dex')
print('Built session media bridge')
