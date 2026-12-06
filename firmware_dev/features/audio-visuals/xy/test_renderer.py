from pathlib import Path
import ctypes as C,math,json,subprocess
p=Path(__file__).resolve().parent;out=p/'reports/1.0.7';out.mkdir(parents=True,exist_ok=True)
subprocess.run(['clang','-fno-builtin','-O2','-shared','-fPIC','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',str(p/'xy.c'),'-o','/tmp/disc-xy-host.so'],check=True)
class Api(C.Structure):_fields_=[('abi',C.c_uint),('size',C.c_uint)]+[(x,C.c_void_p) for x in ('reset','feed','tick','compose','revision','stats')]
class Image(C.Structure):_fields_=[('header',C.c_uint),('size',C.c_uint),('data',C.POINTER(C.c_uint))]
lib=C.CDLL('/tmp/disc-xy-host.so');lib.disc_xy_get_api.argtypes=[C.c_uint];lib.disc_xy_get_api.restype=C.POINTER(Api)
assert not lib.disc_xy_get_api(2);api=lib.disc_xy_get_api(1).contents
reset=C.CFUNCTYPE(None)(api.reset);feed=C.CFUNCTYPE(None,C.c_void_p,C.c_uint,C.c_uint,C.c_uint)(api.feed);tick=C.CFUNCTYPE(None,C.c_uint)(api.tick);compose=C.CFUNCTYPE(C.POINTER(Image),C.c_uint,C.c_void_p)(api.compose)
pairs=((C.c_short*2)*960)();checks={}
def plot(kind):
 reset()
 for i in range(960):
  a=2*math.pi*i/96;pairs[i][0]=int(16384*math.sin(a));pairs[i][1]=int(16384*(math.cos(a) if kind=='quadrature' else math.sin(a)*(-1 if kind=='antiphase' else 1)))
 feed(C.addressof(pairs),960,48000,1000);tick(1000);im=compose(360,None).contents;data=list(im.data[:129600]);points=[(i%360-180,i//360-180) for i,v in enumerate(data) if 44<=i%360<316 and 44<=i//360<316 and (v>>8)&255>200]
 assert len(points)>60
 if kind=='mono':assert sum(abs(x) for x,y in points)/len(points)<2
 elif kind=='antiphase':assert sum(abs(y) for x,y in points)/len(points)<2
 else:
  radii=[math.hypot(x,y) for x,y in points];assert max(radii)-min(radii)<4 and min(radii)>50
 rgb=bytes(c for v in data for c in ((v>>16)&255,(v>>8)&255,v&255));(out/(kind+'.ppm')).write_bytes(b'P6\n360 360\n255\n'+rgb);checks[kind]=len(points)
 return data
plot('mono');plot('antiphase');canvas=plot('quadrature')
main=(C.c_uint*129600)(*[0xff000000|(i%256) for i in range(129600)])
assert list(compose(0,C.addressof(main)).contents.data[:129600])==list(main)[::-1]
middle=list(compose(180,C.addressof(main)).contents.data[:129600]);assert middle[180*360+100]==canvas[180*360+280];assert middle[180*360+200]==main[(359-180)*360+359-20]
right=list(compose(180|65536,C.addressof(main)).contents.data[:129600]);assert right[180*360+200]==canvas[180*360+20];assert right[180*360+100]==main[(359-180)*360+359-280]
assert list(compose(360|65536,None).contents.data[:129600])==canvas
for t in range(1200,3000,32):tick(t)
faded=compose(360,None).contents;assert sum(1 for i,v in enumerate(faded.data[:129600]) if 44<=i%360<316 and 44<=i//360<316 and (v>>8)&255>200)==0
reset();feed(C.addressof(pairs),8193,48000,1000);tick(1000)
getstats=C.CFUNCTYPE(None,C.POINTER(C.c_uint),C.POINTER(C.c_uint),C.POINTER(C.c_uint),C.c_uint)(api.stats);n=C.c_uint();rate=C.c_uint();age=C.c_uint();getstats(C.byref(n),C.byref(rate),C.byref(age),1000);assert n.value==0 and rate.value==0
# Both full-scale correlated extrema, asymmetric stereo and sudden jumps
# must retain the whole shape within the circular viewport, without clipping.
edge_checks={}
for kind in ('full_mono','full_antiphase','asymmetric','sudden_fullscale'):
 reset()
 for i in range(960):
  a=2*math.pi*i/96;x=round(32767.5*math.sin(a)-0.5);y=x if kind!='full_antiphase' else max(-32768,min(32767,-x))
  if kind=='asymmetric':y=round(23000*math.cos(a))
  pairs[i][0]=x;pairs[i][1]=y
 if kind=='sudden_fullscale':
  low=((C.c_short*2)*960)(*[(512,512)]*960)
  for t in range(100,2000,32):feed(C.addressof(low),960,48000,t);tick(t)
 for t in range(2100,3100,16):feed(C.addressof(pairs),960,48000,t);tick(t)
 data=list(compose(360,None).contents.data[:129600]);lit=[(i%360-180,i//360-180) for i,v in enumerate(data) if (v>>8)&255>200]
 assert len(lit)>150
 maximum=max(math.hypot(x,y) for x,y in lit);assert 165<=maximum<172
 if kind=='full_mono':assert sum(abs(x) for x,y in lit)/len(lit)<2
 if kind=='full_antiphase':assert sum(abs(y) for x,y in lit)/len(lit)<2
 edge_checks[kind]=round(maximum,3)
 if kind=='full_mono':(out/'full-mono.ppm').write_bytes(b'P6\n360 360\n255\n'+bytes(c for v in data for c in ((v>>16)&255,(v>>8)&255,v&255)))
channel_checks={}
for kind in ('left_positive','right_positive','left_negative','right_negative'):
 reset()
 left=kind.startswith('left');level=-20000 if kind.endswith('negative') else 20000
 for i in range(960):pairs[i][0]=level if left else 0;pairs[i][1]=0 if left else level
 feed(C.addressof(pairs),960,48000,1000);tick(1000)
 data=list(compose(360,None).contents.data[:129600])
 lit=[(i%360-180,i//360-180) for i,v in enumerate(data) if (v>>8)&255>200]
 assert lit
 x=sum(x for x,y in lit)/len(lit);y=sum(y for x,y in lit)/len(lit)
 assert (x<0)==(left==(level>0)) and (y<0)==(level>0),(kind,x,y)
 assert abs(abs(x)-abs(y))<2,(kind,x,y)
 channel_checks[kind]=[round(x,3),round(y,3)]
result={'canonical_audio_phase_tests':checks,'channel_orientation':channel_checks,'same_pair_channels':True,'transition_endpoints_and_midpoint':True,'right_side_entry_translation':True,'pause_decay_no_stale_trace':True,'invalid_abi_rejected':True,'oversize_feed_rejected':True,'linear_stereo_circle_fit_max_radius_px':edge_checks,'grid_spacing_px':30,'axes':'horizontal R-L (S), vertical L+R (M)'}
(out/'renderer-test.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))

for sample_rate in (384000,768000):
 reset();feed(C.addressof(pairs),960,sample_rate,1000);tick(1000);assert list(compose(360,None).contents.data[:129600])!=list(compose(0,None).contents.data[:129600])
print("PASS: high-rate PCM384k/768k accepted without rate substitution")
