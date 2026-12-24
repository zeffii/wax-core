# Tunes every key's partials, one by one, to the recorded piano: how strong each is and how fast it fades. The recordings are of every third
# key; the keys between take their targets from their two neighbours. Patches kPartialGain and kPartialLoss in the table, builds, listens again.
# Writes partials.json (dB and 1/s, added to the tables' own numbers by export.py).
from nodechk import *
from ana import fitB
import re,json,sys
from concurrent.futures import ProcessPoolExecutor as PP
LV=((.45,7),(.65,10),(.9,15)); T='../../src/nodes/piano3_tables.inc'
def tab(n,s): return np.array([float(x.rstrip('f')) for x in re.search(r' %s\[\d+\] = \{(.*?)\};'%n,s,re.S).group(1).replace('\n','').split(',') if x.strip()])
def put(n,a,s):
    rows=[];row=''
    for v in np.round(a).astype(int):
        t='%d,'%v
        if len(row)+len(t)>150: rows.append(row); row=''
        row+=t
    return re.sub(r' %s\[\d+\] = \{.*?\};'%n,lambda m:' %s[%d] = {\n%s};'%(n,len(a),'\n'.join(rows+[row])),s,flags=re.S)
def wins(m): q=float(np.interp(m,[66,84,108],[1,.45,.2])); return (.06,.06+.42*q),(.06+.85*q,.06+1.65*q),(.06+1.65*q,.06+2.7*q)
HID=-1000.
def lines(x,F,B,m): # dB of every partial in two stretches, nan where it drowns
    out=[]
    for a,b in wins(m):
        y=x[int(a*FS):int(b*FS)]; w=np.hanning(len(y))[:,None]; S=(np.abs(np.fft.rfft(y*w,1<<17,axis=0))**2).sum(1)/(w**2).sum()/len(y); f=FS/(1<<17); r=[]
        for n in range(1,61):
            c=n*F*np.sqrt(1+B*n*n)
            if c>13000: break
            h=max(F*min(.42,.12+.006*n),min(4.,.42*F));   # (uneven strings: the higher, the further off)
            g=S[int((c-h)/f):int((c+h)/f)+1].sum(); e=S[max(0,int((c-.5*F)/f)):int((c-.44*F)/f)+1].mean()+S[int((c+.44*F)/f):int((c+.5*F)/f)+1].mean(); e=e/2*2*h/f
            r.append(10*np.log10(g+1e-20)+(0 if g>4*e else HID))   # hidden in the noise: no more than this
        out.append(r)
    out=np.array(out)
    return np.pad(out,((0,0),(0,60-out.shape[1])),constant_values=np.nan)
def merged(o): # the mean of the touches that show it; if none does, the lowest ceiling
    o=np.array(o); hid=o<HID/2; return np.where(hid.all(0),np.nanmin(o,0),np.nanmean(np.where(hid,np.nan,o),0))
CE=1000*2**(np.arange(0,15)/4.)   # quarter octaves, for the crowd of partials over the sixtieth
def crowd(x):
    out=[]
    for a,b in wins(21):
        y=x[int(a*FS):int(b*FS)]; w=np.hanning(len(y))[:,None]; S=(np.abs(np.fft.rfft(y*w,axis=0))**2).sum(1)/(w**2).sum()/len(y); f=np.fft.rfftfreq(len(y),1/FS); out.append([10*np.log10(S[(f>=c*2**-.125)&(f<c*2**.125)].sum()+1e-20) for c in CE])
    return np.array(out)
def realcrowd(m):
    o=[]
    for v,l in LV:
        x=trim(ref(m,l,8)); e=x[-int(.6*FS):]; w=np.hanning(len(e))[:,None]; S=(np.abs(np.fft.rfft(e*w,axis=0))**2).sum(1)/(w**2).sum()/len(e); f=np.fft.rfftfreq(len(e),1/FS); fl=np.array([10*np.log10(S[(f>=c*2**-.125)&(f<c*2**.125)].sum()+1e-20) for c in CE]); q=crowd(x); o.append(np.where(q>fl+6,q,np.nan)-lvl(x))
    return np.nanmean(o,0)
def real(m):
    F,B=fitB(ref(m,13),m); o=[]
    for v,l in LV: x=trim(ref(m,l,4)); o.append(lines(x,F,B,m)-lvl(x))
    return merged(o)
def lvl(x): return 10*np.log10((x[int(.03*FS):int(.5*FS)]**2).sum(1).mean()+1e-13)
SB=tab('kInharmonicity',open(T).read())
def play(m):
    o=[]; C=[]; W=[]; B=SB[m-21]; F=440*2**((m-69)/12)/np.sqrt(1+B)
    for v,l in LV:
        fn='/tmp/pf%d.f32'%m; subprocess.run(['./node',fn,'48000','2.8','knock=-60,keyup=-60'],input='0.0 %d %f 99\n'%(m,v),text=True,capture_output=True,check=True); x=np.fromfile(fn,'f4').reshape(-1,2).astype(float); os.remove(fn); o.append(lines(x,F,B,m)-lvl(x)); C.append(crowd(x)-lvl(x)); W.append(lvl(x))
    q=merged(o); return np.where(q<HID/2,np.nan,q),np.nanmean(C,0),np.mean(W)
def rebuild(): subprocess.run(['bash','mk.sh'],check=True)
if __name__=='__main__':
    import warnings; warnings.filterwarnings('ignore'); warnings_env=os.environ.setdefault('PYTHONWARNINGS','ignore')
    KS=list(range(21,109,3)); keys=list(range(21,109)); PO=PP(2); R=dict(zip(KS,PO.map(real,KS))); RC=dict(zip(KS,PO.map(realcrowd,KS)))
    def between(R,m):
        lo=min(max(k for k in KS if k<=m),105); a=(m-lo)/3; x,y=R[lo],R[lo+3]
        if a%1==0 and m in R: return R[m]
        both=(x<HID/2)&(y<HID/2); hx,hy=np.where(x<HID/2,np.nan,x),np.where(y<HID/2,np.nan,y); low=np.maximum(x,y); x,y=hx,hy
        q=np.where(np.isnan(x),np.where(a>.5,y,np.nan),np.where(np.isnan(y),np.where(a<.5,x,np.nan),x*(1-a)+y*a)); return np.where(both,low,q)
    goal={m:between(R,m) for m in keys}; crowds={m:between(RC,m) for m in keys}
    s=open(T).read(); first=tab('kFirstPartial',s).astype(int); G0=tab('kPartialGain',s); L0=tab('kPartialLoss',s); old=json.load(open('partials_from.json')); G=np.zeros(len(G0)); L=np.zeros(len(G0)); ROUNDS=int(sys.argv[1])
    A=np.arange(len(CE))
    for it in range(ROUNDS+1):
        N=dict(zip(keys,PO.map(play,keys))); e=[];d=[];ec=[];dc=[]
        if it==0: LEVEL={m:N[m][2] for m in keys}
        for m in keys:
            i=first[m-21]; n=first[m-20]-i; c=min(n,60); w=wins(m); mid=[sum(x)/2 for x in w]; dt=mid[1]-mid[0]
            def errs(D): # level now, and how much more slowly it fades (dB over dt), both later stretches weighing in
                q1=D[1]-D[0]; q2=(D[2]-D[0])*dt/(mid[2]-mid[0]); return D[0],np.where(np.isnan(q2),q1,np.where(np.isnan(q1),q2,.5*q1+.5*q2))
            D=(N[m][0]-goal[m])[:,:c]; h=goal[m][:,:c]<HID/2; D=np.where(h,np.where(D+HID>-4,np.minimum(D+HID+4,8),np.nan),D); g,q=errs(D); e.append(np.nanmean(abs(g[:24]))); d.append(np.nanmean(abs(q[:24])))
            f0=440*2**((m-69)/12); B=SB[m-21]; k=np.arange(1,n+1); hz=k*f0*np.sqrt((1+B*k*k)/(1+B)); gc=qc=None
            if n>62 and hz[60]<9000:
                gc,qc=errs(N[m][1]-crowds[m]); use=CE>hz[60]*1.1; gc=np.where(use,gc,np.nan); qc=np.where(use,qc,np.nan); ec.append(np.nanmean(abs(gc))); dc.append(np.nanmean(abs(qc)))
            if it==ROUNDS: continue
            ok=~np.isnan(g); G[i:i+c][ok]-=.8*np.clip(g[ok],-15,15)
            q_=np.clip(q,-12,12); okq=~np.isnan(q); L[i:i+c][okq]+=.7*q_[okq]/8.686/dt; G[i:i+c][okq]+=.35*q_[okq]*mid[0]/dt
            if gc is not None and (~np.isnan(gc)).any():
                x=np.log2(hz[60:]/1000)*4; ok=~np.isnan(gc); G[i+60:i+n]-=.7*np.interp(x,A[ok],np.clip(gc[ok],-12,12)); ok=~np.isnan(qc)
                if ok.any(): z=np.interp(x,A[ok],np.clip(qc[ok],-12,12)); L[i+60:i+n]+=.6*z/8.686/dt; G[i+60:i+n]+=.3*z*mid[0]/dt
            G[i:i+n]-=N[m][2]-LEVEL[m]   # the key as a whole stays as loud as it was: louder would run into the bass's soft clip
            oldG,oldL=np.array(old['gain'][i:i+n]),np.array(old['loss'][i:i+n]); G[i:i+n]=np.clip(oldG+G[i:i+n],-30,26)-oldG; L[i:i+n]=np.clip(oldL+L[i:i+n],-25,60)-oldL
        print(it,'level error dB',np.round([np.mean(e[k:k+15]) for k in range(0,88,15)],1),'fade',np.round([np.mean(d[k:k+15]) for k in range(0,88,15)],1),'| crowd level %.1f fade %.1f'%(np.nanmean(ec),np.nanmean(dc)),flush=True)
        if it==ROUNDS: break
        q=put('kPartialGain',np.clip(G0+G*100,-32000,32000),s); q=put('kPartialLoss',L0+L*100,q); open(T,'w').write(q); json.dump(dict(gain=(np.array(old['gain'])+G).round(2).tolist(),loss=(np.array(old['loss'])+L).round(3).tolist()),open('partials.json','w')); rebuild()
