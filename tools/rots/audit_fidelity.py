"""Measure the packed preview against each local native binding.

Run with the generated AnimForge directory and destination CSV as arguments.
Distances are pelvis-relative in game units. Angle columns are in degrees.
Normalized columns adjust for source torso and leg lengths independently.
"""
from pathlib import Path
import re
import numpy as np,sys,json,base64,zlib,csv,functools,collections
folder=src=Path(sys.argv[1])
def read(folder,key):
 if not re.fullmatch(r"[a-zA-Z0-9_-]+",key):raise ValueError(key)
 raw=(folder/'ForgeData'/(key+'.js')).read_bytes().strip()
 k,blob=json.loads(raw[13:-2]);assert k==key
 raw=zlib.decompress(base64.b64decode(blob if isinstance(blob,str) else blob['body']));n=int.from_bytes(raw[:4],'little')
 h=json.loads(raw[4:4+n])
 return h,{k:np.frombuffer(raw,dtype=a['type'],count=np.prod(a['shape']),offset=4+n+a['at']).reshape(a['shape'])for k,a in h['arrays'].items() if k in ['joints','matrices','weapon','blade1','blade2','way','emitter','offhand']}
@functools.cache
def rig(name):
 h,a=read(src,name)
 return dict(zip(h['bones'],enumerate(a['joints'])))
def pos(m,i,pt):return m[:,i,:,:3]@pt+m[:,i,:,3]
def norm(x):return np.linalg.norm(x,axis=-1)
def angle(x,y):
 return np.degrees(np.arccos(np.clip(np.sum(x*y,axis=-1)/np.maximum(norm(x)*norm(y),1e-8),-1,1)))
names=['hip','knee','ankle','shoulder','elbow','wrist']
ja=['femurYZ','tibia','talus','humerus','radius','hand']
mapping=json.loads((folder/'mapped.json').read_text())
rows=[];fail=[]
fidelity=json.loads((folder/'fidelity.json').read_text()) if (folder/'fidelity.json').exists() else {}
catalog={r['path']:r for r in json.loads((src/'originals.json').read_text())}
items={r['key']:r for r in catalog.values() if r['path'] in mapping}
if fidelity and (src/'combos.json').exists():
 for combo in json.loads((src/'combos.json').read_text()):
  if all(p['path'] in mapping for p in combo['parts']):
   for p in combo['parts']:
    items.setdefault(p['native'],dict(catalog[p['path']],key=p['native'],model=combo['model']))
if fidelity and set(items)!=set(fidelity):raise ValueError('Missing or stale retargets')
for c in items.values():
 ref=mapping.get(c['path'])
 if not ref:continue
 ref=fidelity.get(c['key'],ref)
 if fidelity and (ref["model"]!=c["model"] or ref["sha256"]!=c["sha256"]):raise ValueError(c["key"])
 h,m=read(src,c['key']);t,u=read(folder,ref['key'])
 assert h['frames']==t['frames']==c['frames'] and abs(h['seconds']-t['seconds'])<1e-6
 assert all(np.isfinite(v).all()for v in u.values())
 n=rig(c['model']);b=rig('ja_kyle')
 try:
  x=np.array([pos(m['matrices'],*n[k+'_'+s+'_g']) for s in 'RL' for k in names]+[pos(m['matrices'],*n['head_g'])]).transpose(1,0,2)
  y=np.array([pos(u['matrices'],*b[s+k]) for s in 'rl' for k in ja]+[pos(u['matrices'],*b['cranium'])]).transpose(1,0,2)
 except KeyError as e:
  fail.append((c['model'],str(e)));continue
 r=dict(key=c['key'],clip=c['clip'],actor=c['actor'],profile=ref.get('profile','pick'),ticks=len(x),hands=ref.get('hands','r'))
 def at(q):return q[:,[0,6]].mean(1)
 delta=at(y)-at(x)
 r['travel']=norm(delta[:,:2]).max()
 r['height']=abs(delta[:,2]).mean()
 # Pelvis-relative joint positions in viewer coordinates.
 x=x-at(x)[:,None,:];y=y-at(y)[:,None,:]
 for i,k in enumerate(names):
  err=norm(x[:,[i,i+6]]-y[:,[i,i+6]])
  r[k]=err.mean();r[k+'Max']=err.max()
  if i%3:
   d=angle(x[:,[i,i+6]]-x[:,[i-1,i+5]],y[:,[i,i+6]]-y[:,[i-1,i+5]])
   r[k+'Angle']=d.mean();r[k+'AngMax']=d.max()
 # Measure shrug relative to the neck in the rotating chest frame.
 # Compare changes from each rig's own neutral stance.
 def raised(track,rig,neck,chest,sides):
  local=track['matrices'][:,rig[chest][0],:,2]
  base=pos(track['matrices'],*rig[neck])
  return np.stack([((pos(track['matrices'],*rig[s])-base)*local).sum(1)
                   -(rig[s][1][2]-rig[neck][1][2]) for s in sides],axis=1)
 source=raised(m,n,'neck_g','spine3_g',['shoulder_R_g','shoulder_L_g'])
 target=raised(u,b,'cervical','thoracic',['rhumerus','lhumerus'])
 shrug=target-source
 r['rig']=c['model']
 r['shrugMean']=abs(shrug).mean()
 r['shrugPeak']=abs(shrug).max()
 r['shrugTick']=int(np.argmax(abs(shrug))//2)
 r['tiltError']=abs(shrug[:,0]-shrug[:,1]).mean()
 r['shrugStep']=abs(np.diff(shrug,axis=0)).max(initial=0)
 def axis(track,rig,name,col):
  return track['matrices'][:,rig[name][0],:,col].astype(float)
 for col,label in [(1,'look'),(2,'headUp')]:
  err=angle(axis(m,n,'head_g',col),axis(u,b,'cranium',col))
  r[label]=err.mean()
  r[label+'Max']=err.max()
 for i,name in [(3,'upperArm'),(4,'forearm')]:
  errors=[]
  for side,j in [('r',0),('l',6)]:
   neutral=norm(b[side+ja[i+1]][1]-b[side+ja[i]][1])
   errors.append(abs(norm(y[:,j+i+1]-y[:,j+i])-neutral))
  r[name+'Stretch']=np.max(errors)
 # Measure elbow flexion directly, separate from the two segment axes.
 def flex(q):
  return angle(q[:,[4,10]]-q[:,[3,9]],q[:,[5,11]]-q[:,[4,10]])
 bend=abs(flex(x.astype(float))-flex(y.astype(float)))
 r["bend"]=bend.mean()
 r["bendMax"]=bend.max()
 r["bendTick"]=int(np.argmax(bend)//2)
 r["bendStep"]=abs(np.diff(flex(y.astype(float))-flex(x.astype(float)),axis=0)).max(initial=0)
 r['head']=norm(x[:,-1]-y[:,-1]).mean()
 r['pose']=norm(x-y).mean()
 r['upper']=norm(x[:,[3,4,5,9,10,11]]-y[:,[3,4,5,9,10,11]]).mean()
 r['lower']=norm(x[:,[0,1,2,6,7,8]]-y[:,[0,1,2,6,7,8]]).mean()
 leg=33.07609/np.mean([n['hip_'+s+'_g'][1][2]for s in 'RL'])
 spine=23.62333/(n['head_g'][1][2]-33.07609/leg)
 scaled=x*np.array([leg]*3+[spine]*3+[leg]*3+[spine]*4)[None,:,None]
 r["normalized"]=norm(y-scaled).mean()
 r["scaledSpike"]=norm(np.diff(y-scaled,axis=0)).max(initial=0)
 r["activity"]=norm(x-x[0]).max()
 r['spike']=norm(np.diff(y-x,axis=0)).max(initial=0)
 r['blade']=r['base']=r['tip']=None
 r['hiltAxis']=r['reversedTicks']=r['emitterBase']=None
 if 'blade1'in m:
  weapon=m['blade1'];bolt=u['weapon'];emitter=u['emitter']
  sourceAxis=weapon[...,2].astype(float)
  targetAxis=emitter[...,2].astype(float)
  r['blade']=angle(sourceAxis,targetAxis).max()
  r['hiltAxis']=angle(sourceAxis,bolt[...,2].astype(float)).max()
  r['reversedTicks']=int(np.sum(np.sum(sourceAxis*targetAxis,axis=1)<0))
  r['base']=norm(weapon[...,3]-bolt[...,3]+delta).mean()
  start,end=ref.get('nativeBlade',(0,40))
  offset=weapon[...,3]-emitter[...,3]+delta
  r['emitterBase']=norm(offset+start*sourceAxis).mean()
  r['tip']=norm(offset+end*sourceAxis-40*targetAxis).mean()
 r['leftBlade']=None
 if 'blade2' in m and 'offhand' in u:
  r['leftBlade']=angle(m['blade2'][...,2],u['offhand'][...,2]).max()
 # Detect compression from source translations, regardless of clip name.
 dz = n["spine3_g"][1][2]-n["spine2_g"][1][2]
 axis2 = axis(m,n,"spine2_g",2)
 axial = pos(m["matrices"],*n["spine3_g"])-pos(m["matrices"],*n["spine2_g"])
 r["compressedTicks"] = int(np.sum(np.sum(axial*axis2,axis=1)<.7*dz))
 r["wristStep"] = norm(np.diff(y[:,[5,11]]-x[:,[5,11]],axis=0)).max(initial=0)
 r["wristStepTick"] = int(np.argmax(norm(np.diff(y[:,[5,11]]-x[:,[5,11]],axis=0)))//2+1) if len(y)>1 else 0
 r["invertedTicks"] = int(np.sum(x[:,-1,2]<0))
 r["headWorldZ"] = abs(y[:,-1,2]+delta[:,2]-x[:,-1,2]).mean()
 r['det']=np.max(np.abs(np.linalg.det(u['matrices'][...,:3])-1))
 rows.append(r)
 if len(rows)%400==0:print(len(rows),flush=True)
if fail:raise ValueError(fail)
with Path(sys.argv[2]).open('w',newline='')as f:
 w=csv.DictWriter(f,fieldnames=rows[0]);w.writeheader();w.writerows(rows)
print('assessed',len(rows),sum(x['ticks']for x in rows),'missing',collections.Counter(fail))
for k in ['pose','upper','lower','travel','height','shoulder','elbow','wrist','wristAngle','head','knee','ankle','blade','base','tip','spike']:
 v=[x for x in rows if x[k] is not None]
 print(k,np.percentile([x[k]for x in v],[50,95,100]).round(2),'worst',max(v,key=lambda x:x[k])['clip'])
