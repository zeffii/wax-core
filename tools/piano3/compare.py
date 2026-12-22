import json, numpy as np, subprocess
from ana import *; from p3 import *; from scipy.signal import resample_poly
from scipy.io import wavfile
import os
V=os.environ.get('PV','n'); FITS={m:json.load(open(('nfit%d.json' if V=='n' else 'fit%d.json')%m)) for m in((24,33,42,51,60,69,78,87,96) if V=='n' else (33,51,60,69,84,96))}; KEYS=sorted(FITS); MT=0.0625
def params(m,vel):   # between the fitted notes everything runs smoothly
    I=lambda fn:float(np.exp(PchipInterpolator(KEYS,np.log([fn(FITS[k]) for k in KEYS]))(np.clip(m,KEYS[0],KEYS[-1]))))
    P=lambda n:I(lambda j:j['par'][n]); p=P('p'); g=dict(B=I(lambda j:j['B']),**{n:P(n) for n in('b1','b2','b3','det','Mh','pos','side','Yk')},p=p)
    g['K']=I(lambda j:j['par']['K']*5e-4**j['par']['p'])/5e-4**p
    g['v']=float(np.exp(np.interp(vel,[.05,.19,.5,.81,1.],np.log([P('v0')*.55,P('v0'),P('v1'),P('v2'),P('v2')*1.35])))); return voice(m,g)
def damp(x,at):   # the damper comes down
    if at is None: return x
    i=int(at*FS); y=x.copy(); n=len(x)-i
    if n>0: y[i:]*=np.exp(-np.arange(n)/FS/.09).reshape(-1,*[1]*(x.ndim-1))
    return y
def model(m,vel,secs,off=None):
    g=params(m,vel); f,h=render(m,g,secs); y=mic(m,damp(f,off),h,.3*np.clip((m-62)/18,0,1)); return y*10**(-17/20)
def real(m,vel,secs,off=None):
    lay=int(np.clip(round(vel*16),1,16)); b=min([k for k in range(21,109) if k%3==0],key=lambda k:abs(k-m)); x=ref(b,lay,secs*1.2+.5)
    if b!=m: r=2**((m-b)/12); t=np.arange(int(len(x)/r))*r; x=np.stack([np.interp(t,np.arange(len(x)),x[:,c]) for c in(0,1)],1)
    x=np.pad(x,((0,max(0,int(secs*FS)-len(x))),(0,0)))[:int(secs*FS)]; return damp(x,off if m<89 else None)
def play(fn,notes,secs):
    o=np.zeros((int(secs*FS)+FS,2))
    for t,m,v,d in notes:
        s=min(7.,secs-t*MT); x=fn(m,v,s,d*MT); i=int(t*MT*FS); o[i:i+len(x)]+=x
    return o[:int(secs*FS)]
NN=['C-','C#','D-','D#','E-','F-','F#','G-','G#','A-','A#','B-']
def piano2(notes,secs):
    T=int(np.ceil(secs/MT)); T+=(-T)%16; import os; os.path.exists('/tmp/p2.wav') and os.remove('/tmp/p2.wav'); cols=8; rows=[['... ..']*cols for _ in range(T)]; busy=[0]*cols
    for t,m,v,d in sorted(notes):
        c=min(range(cols),key=lambda c:busy[c]); assert busy[c]<=t,(t,busy); rows[t][c]='%s%d %02X'%(NN[m%12],m//12-1,round(v*255)); e=t+d
        if e<T: rows[e][c]='=== ..'
        busy[c]=e+1
    src=open('../../src/app/machine_table.inc').read(); import re
    j=json.loads(json.loads(re.search(r'\{"piano2", "[^"]*", false, "", false, ("(?:[^"\\]|\\.)*")',src).group(1))); ex=len(j['exposed']); j['noteColumns']=8; j['graph']['voices']=16
    base=json.load(open('../../tests/songs/djembe.wax'))['instruments']['master']; [n['params'].update(bpm=120) for n in base['graph']['nodes'] if 'bpm' in n.get('params',{})]; assert any(n['type']=='song' or 'bpm' in n.get('params',{}) for n in base['graph']['nodes'])
    s={"format":"webtracker","version":1,"song":{"name":"p2","bpm":120,"ticksPerBeat":8,"length":T},"instruments":{"master":base,"p":j},"samples":{},"lanes":[{"id":"master","instrument":"master","patterns":{},"placements":[]},{"id":"p","instrument":"p","patterns":{"a":{"name":"a","index":0,"rows":[' '.join(r+['..']*ex+['......']) for r in rows]}},"placements":[{"puid":"a","start":0,"length":T}]}]}
    json.dump(s,open('/tmp/p2.wax','w')); r=subprocess.run(['../../build/wax-render','/tmp/p2.wax','/tmp/p2.wav'],capture_output=True,text=True)
    assert r.returncode==0, r.stderr[-400:]
    sr,x=wavfile.read('/tmp/p2.wav'); x=x.astype(float); x=x if sr==FS else resample_poly(x,FS//np.gcd(FS,sr),sr//np.gcd(FS,sr),axis=0); open('/tmp/p2.log','w').write(r.stdout); return np.pad(x,((0,max(0,int(secs*FS)-len(x))),(0,0)))[:int(secs*FS)]
if __name__=='__main__':
    rms=lambda x:np.sqrt((x**2).mean()); setl=lambda x,db=-21:x*10**(db/20)/rms(x); gap=np.zeros((int(.5*FS),2)); log=[]; out=[]; t=0
    def add(x,name):
        global t
        out.extend([x,gap]); log.append((name,t)); t+=len(x)/FS+.5
    single=[(0,33,.8,30),(36,51,.8,30),(72,60,.25,14),(88,60,.8,30),(124,69,.8,26),(156,84,.8,18)]
    phrase=[]; bars=[((38,50),(62,65,69,72)),((43,50),(62,65,71,74)),((36,48),(60,64,67,71)),((33,45),(60,64,67,69)),((38,50),(62,65,69,77)),((31,43),(59,65,69,76)),((36,48),(60,64,67,74))]
    for b,(lo_,hi_) in enumerate(bars):
        s=b*32; L=64 if b==6 else 30; phrase.append((s,lo_[0],.55,L)); phrase.append((s+(6 if b%2 else 4),lo_[1],.35,L-7))
        for i,n in enumerate(hi_[:3]): phrase.append((s+8+(i*3 if b%3==1 else i*2),n,.32+.05*i,L-14))
        phrase.append((s+(14 if b%3 else 16),hi_[3],.62+.03*b,L-17))
        if b in(1,3,5): phrase.append((s+24,hi_[3]+(3 if b!=3 else 7),.5,6))
    phrase=[(int(a),int(m),v,int(d)) for a,m,v,d in phrase]
    for what,notes,secs in(('single notes',single,12.),('phrase',phrase,18.5)):
        for name,fn in(('real grand',lambda:play(real,notes,secs)),('Piano 3',lambda:play(model,notes,secs)),('Piano 2',lambda:piano2(notes,secs))): add(setl(fn()),what+', '+name)
    o=np.concatenate(out); print('peak',abs(o).max()); o*=.95/max(1e-9,abs(o).max()); wavfile.write('piano comparison.wav',FS,(o*32767).astype('i2'))
    for n,a in log: print('%d:%04.1f %s'%(a//60,a%60,n))
