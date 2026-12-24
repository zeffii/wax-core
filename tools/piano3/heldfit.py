# How much each key's highest partials (over 3.2 kHz) hold back on a hard blow, so that loud notes do not glare (held.json).
from chord import *
import json,re
T='../../src/nodes/piano3_tables.inc'; KA=list(range(21,109,3)); VL=((.55,9),(.7,11),(.85,14),(1.,16)); V=np.array([v for v,_ in VL])
S3=[butter(3,b,'band',fs=FS,output='sos') for b in ((4000,6000),(6000,9000))]; OC=np.log2(np.array([4900,7300])/3200)
def T3(x): return np.array([[10*np.log10((sosfiltfilt(s,x,axis=0)[int(a*FS):int(b*FS)]**2).sum(1).mean()+1e-13) for a,b in ((.06,.2),(.2,.5),(.5,1))] for s in S3])-lv(x)
def r1(m): 
    o=[]
    for v,l in VL:
        x=trim(ref(m,l,8)); q=T3(x); e=np.array([10*np.log10((sosfiltfilt(s,x[-int(.6*FS):],axis=0)**2).sum(1).mean()+1e-13) for s in S3])-lv(x); q[q<e[:,None]+14]=np.nan; o.append(q)
    return np.array(o)
def n1(m): return np.array([T3(play([(m,v)])) for v,_ in VL])
def put(a): s=open(T).read(); s=re.sub(r' kHeldBack\[88\] = \{.*?\};',lambda m:' kHeldBack[88] = {\n'+','.join('%.2ff'%v for v in a)+',};',s,flags=re.S); open(T,'w').write(s); subprocess.run(['bash','mk.sh'],check=True)
if __name__=='__main__':
    import warnings; warnings.filterwarnings('ignore')
    h=np.interp(KA,np.arange(21,109),json.load(open('held.json')))
    with PP(2) as p:
        R=np.array(list(p.map(r1,KA)))
        for it in range(4):
            D=np.array(list(p.map(n1,KA)))-R; sl=[]
            for d in D:
                q=[]
                for b in range(2):
                    for w in range(3):
                        y=d[:,b,w]; ok=~np.isnan(y)
                        if ok.sum()>=3: q.append(np.polyfit(V[ok],y[ok],1)[0]/OC[b])
                sl.append(np.mean(q) if q else 0)
            sl=np.array(sl); print(it,'excess dB/unit',sl.round(),'\n held',h.round(),flush=True)
            if it==3: break
            h=np.clip(h+.7*np.convolve(np.pad(sl,1,'edge'),[.2,.6,.2],'valid'),0,60); put(np.interp(np.arange(21,109),KA,h))
    json.dump(np.interp(np.arange(21,109),KA,h).tolist(),open('held.json','w'))
