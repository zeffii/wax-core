# Tunes every key's partials, one by one, to the recorded piano: how strong each is and how fast it fades. The recordings are of every third
# key; the keys between take their targets from their two neighbours. Patches kPartialGain and kPartialLoss in the table, builds, listens again.
# Writes partials.json (dB and 1/s, added to the tables' own numbers by export.py).
from nodechk import *
from ana import fitB
import re,json,sys
from concurrent.futures import ProcessPoolExecutor as PP
LV=((.3,5),(.55,9),(.8,13)); T='../../src/nodes/piano3_tables.inc'
def tab(n,s): return np.array([float(x.rstrip('f')) for x in re.search(r' %s\[\d+\] = \{(.*?)\};'%n,s,re.S).group(1).replace('\n','').split(',') if x.strip()])
def put(n,a,s):
    rows=[];row=''
    for v in np.round(a).astype(int):
        t='%d,'%v
        if len(row)+len(t)>150: rows.append(row); row=''
        row+=t
    return re.sub(r' %s\[\d+\] = \{.*?\};'%n,lambda m:' %s[%d] = {\n%s};'%(n,len(a),'\n'.join(rows+[row])),s,flags=re.S)
def wins(m): q=float(np.interp(m,[66,84,108],[1,.45,.2])); return (.06,.06+.42*q),(.06+.85*q,.06+1.65*q)
def lines(x,F,B,m): # dB of every partial in two stretches, nan where it drowns
    out=[]
    for a,b in wins(m):
        y=x[int(a*FS):int(b*FS)]; w=np.hanning(len(y))[:,None]; S=(np.abs(np.fft.rfft(y*w,1<<17,axis=0))**2).sum(1)/(w**2).sum()/len(y); f=FS/(1<<17); r=[]
        for n in range(1,61):
            c=n*F*np.sqrt(1+B*n*n)
            if c>13000: break
            h=max(.12*F,4.); g=S[int((c-h)/f):int((c+h)/f)+1].sum(); e=S[max(0,int((c-.45*F)/f)):int((c-.3*F)/f)+1].mean()+S[int((c+.3*F)/f):int((c+.45*F)/f)+1].mean(); e=e/2*2*h/f
            r.append(10*np.log10(g+1e-20) if g>4*e else np.nan)
        out.append(r)
    out=np.array(out); return np.pad(out,((0,0),(0,60-out.shape[1])),constant_values=np.nan)
def real(m):
    F,B=fitB(ref(m,13),m); o=[]
    for v,l in LV: x=trim(ref(m,l,3)); o.append(lines(x,F,B,m)-lvl(x))
    return np.nanmean(o,0)
def lvl(x): return 10*np.log10((x[int(.03*FS):int(.5*FS)]**2).sum(1).mean()+1e-13)
SB=tab('kInharmonicity',open(T).read())
def play(m):
    o=[]; B=SB[m-21]; F=440*2**((m-69)/12)/np.sqrt(1+B)
    for v,l in LV:
        fn='/tmp/pf%d.f32'%m; subprocess.run(['./node',fn,'48000','2.0','knock=-60,keyup=-60'],input='0.0 %d %f 99\n'%(m,v),text=True,capture_output=True,check=True); x=np.fromfile(fn,'f4').reshape(-1,2).astype(float); os.remove(fn); o.append(lines(x,F,B,m)-lvl(x))
    return np.nanmean(o,0)
def rebuild(): subprocess.run('cmake --build ../../build --target waxcore && g++ -std=c++20 -O2 -I../../src node.cpp ../../build/libwaxcore.a $(find ../../build -name "libqjs*.a") -I$(dirname $(dirname $(find ../../build -path "*include/nlohmann/json.hpp" | head -1))) -lpthread -ldl -o node',shell=True,check=True)
if __name__=='__main__':
    import warnings; warnings.filterwarnings('ignore'); warnings_env=os.environ.setdefault('PYTHONWARNINGS','ignore')
    KS=list(range(21,109,3)); keys=list(range(21,109)); PO=PP(2); R=dict(zip(KS,PO.map(real,KS))); goal={}
    for m in keys:
        lo=min(max(k for k in KS if k<=m),105); a=(m-lo)/3; x,y=R[lo],R[lo+3]; goal[m]=np.where(np.isnan(x),np.where(a>.5,y,np.nan),np.where(np.isnan(y),np.where(a<.5,x,np.nan),x*(1-a)+y*a)) if a%1 else R[m]
    s=open(T).read(); first=tab('kFirstPartial',s).astype(int); G0=tab('kPartialGain',s); L0=np.zeros(len(G0)); G=np.zeros(len(G0)); L=np.zeros(len(G0))
    for it in range(6):
        N=dict(zip(keys,PO.map(play,keys))); e=[];d=[];rough=[]
        for m in keys:
            i=first[m-21]; c=min(first[m-20]-i,60); D=N[m]-goal[m]; g=D[0][:c]; q=(D[1]-D[0])[:c]; w=wins(m); dt=(sum(w[1])-sum(w[0]))/2; e.append(np.nanmean(abs(g[:24]))); d.append(np.nanmean(abs(q[:24])))
            if it==5: continue
            ok=~np.isnan(g); G[i:i+c][ok]=np.clip(G[i:i+c][ok]-.8*np.clip(g[ok],-15,15),-24,24)
            if ok.any(): last=np.flatnonzero(ok)[-1]; tail=G[i+max(0,last-4):i+last+1].mean(); n=first[m-20]-i; G[i+last+1:i+n]=tail*np.exp(-np.arange(n-last-1)/12)
            ok=~np.isnan(q); L[i:i+c][ok]=np.clip(L[i:i+c][ok]+.7*np.clip(q[ok],-12,12)/8.686/dt,-20,40)
            G[i:i+c][~np.isnan(q)]+= (.35*np.clip(q,-12,12)*(sum(w[0])/2)/dt)[~np.isnan(q)]
        print(it,'level error dB',np.round([np.mean(e[k:k+15]) for k in range(0,88,15)],1),'fade error dB',np.round([np.mean(d[k:k+15]) for k in range(0,88,15)],1),flush=True)
        if it==5: break
        q=put('kPartialGain',np.clip(G0+G*100,-32000,32000),s); q=put('kPartialLoss',L*100,q); open(T,'w').write(q); json.dump(dict(gain=G.round(2).tolist(),loss=L.round(3).tolist()),open('partials.json','w')); rebuild()
