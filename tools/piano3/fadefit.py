# The fade of every overtone in four stretches, from the recordings; fade/fade.cpp fits the strings to it (sides.json, and the loss and level in partials.json).
import partialfit as PF
from partialfit import *
def wins4(m): q=float(np.interp(m,[66,84,108],[1,.45,.2])); return tuple((.05+a*q,.05+b*q) for a,b in ((0,.32),(.3,.85),(.8,1.7),(1.65,2.75)))
PF.wins=wins4; PF.LV=((.45,7),(.7,11),(.9,15)); KS=list(range(21,109,3)); keys=list(range(21,109))
def between(R,m):
    if m in R: return R[m]
    lo=min(max(k for k in KS if k<=m),105); a=(m-lo)/3; x,y=R[lo],R[lo+3]; both=(x<HID/2)&(y<HID/2); hx,hy=np.where(x<HID/2,np.nan,x),np.where(y<HID/2,np.nan,y); low=np.maximum(x,y)
    return np.where(both,low,np.where(np.isnan(hx),np.where(a>.5,hy,low if False else np.nan),np.where(np.isnan(hy),np.where(a<.5,hx,np.nan),hx*(1-a)+hy*a)))
ONSET={}   # how far each partial's first 50 ms stand over what follows: as it was, for that part was right
def solve(goal):
    first=tab('kFirstPartial',open(T).read()).astype(int); q=[]
    for m in keys:
        w=wins4(m); c=min(first[m-20]-first[m-21],60)
        for n in range(1,c+1):
            g=goal[m][:,n-1]; ok=~np.isnan(g)
            if ok[:2].sum()<1 or ok.sum()<2: continue
            q.append('%d %d '%(m,n)+' '.join('%.4f %.4f'%x for x in w)+' '+' '.join('0 1' if not o and 0 else ('%.2f %d'%((v-HID,1) if v<HID/2 else (v,0)) if o else '99 1') for v,o in zip(g,ok))+' %.3f'%ONSET.get((m,n),999.))
    s=open(T).read()
    for n in ('kPartialLoss','kSideGain','kSideLoss','kPartialGain'): s=s.replace('constexpr std::int16_t %s['%n,'std::int16_t %s['%n)
    (os.makedirs('fade/nodes',exist_ok=True),open('fade/nodes/piano3_tables.inc','w'))[1].write(s); os.system('cp ../../src/nodes/piano3_strings.h fade/nodes/'); os.path.exists('fade/fade') and os.remove('fade/fade')
    subprocess.run('g++ -std=c++20 -O3 -march=native -ffast-math -include memory -Ifade -I../../src fade/fade.cpp -o fade/fade',shell=True,check=True)
    return np.array([[float(v) for v in l.split()] for l in subprocess.run(['fade/fade'],input='\n'.join(q)+'\n',text=True,capture_output=True,check=True).stdout.splitlines()])
if __name__=='__main__':
    import warnings,time; warnings.filterwarnings('ignore'); np.set_printoptions(precision=1,suppress=True,linewidth=170)
    PO=PP(2); R=dict(zip(KS,np.load('/tmp/fade_real.npy') if os.path.exists('/tmp/fade_real.npy') else PO.map(real,KS))); np.save('/tmp/fade_real.npy',np.array([R[k] for k in KS])); goal={m:between(R,m) for m in keys}
    s=open(T).read(); first=tab('kFirstPartial',s).astype(int); PJ=json.load(open('partials.json')); G=np.array(PJ['gain']); G0=tab('kPartialGain',s)-G*100; L=np.array(PJ['loss']); SG=tab('kSideGain',s)/100 if len(tab('kSideGain',s))==len(G) else np.zeros(len(G)); SL=tab('kSideLoss',s)/100 if len(tab('kSideLoss',s))==len(G) else np.zeros(len(G)); own=None; cor={}; ROUNDS=int(sys.argv[1]); LEVEL=None
    rel=lambda a,w=None:a-np.nanmean(a,1,keepdims=True)
    for it in range(ROUNDS+1):
        N=dict(zip(keys,PO.map(play,keys))); LEVEL=LEVEL or {m:N[m][2] for m in keys}
        see=np.concatenate([(lambda g:np.abs(np.where(g<HID/2,np.nan,N[m][0]-g))[:,:40].ravel())(goal[m]) for m in keys]); shp=np.concatenate([(lambda d:np.abs(d-np.nanmean(d,0)).ravel())(np.where(goal[m]<HID/2,np.nan,N[m][0]-goal[m])[:,:40]) for m in keys])
        print(it,'heard against the recordings, dB: level and shape %.2f, shape alone %.2f'%(np.nanmean(see),np.nanmean(shp)),flush=True)
        if it==ROUNDS: break
        want={m:goal[m]-cor.get(m,0) for m in keys}; X=solve(want); ONSET.update({(int(x[0]),int(x[1])):x[14] for x in X}); K=X[:,0].astype(int); Q=X[:,1].astype(int)-1; H=np.array([N[k][0][:,q] for k,q in zip(K,Q)]); D=H-X[:,10:14]; off=np.nanmean(D[:,:2],1); off=np.where(np.isnan(off),np.nanmean(D,1),off)
        for k in keys: cor.setdefault(k,np.zeros_like(goal[k]))
        d=np.nan_to_num(np.clip(D-off[:,None],-8,8)) # what the board and the rest add to the shape: allowed for in the next solution
        for r_,(k,q) in enumerate(zip(K,Q)): cor[k][:,q]=.5*cor[k][:,q]+.5*d[r_] if it else .7*d[r_]
        X=solve({m:goal[m]-cor[m] for m in keys}); at=first[K-21]+Q; g=np.array([goal[k][:,q]-cor[k][:,q] for k,q in zip(K,Q)]); hid=g<HID/2; e=np.where(hid,np.nan,g-X[:,6:10]-off[:,None]); w=np.array([1,1,.6,.3])[None]; dg=np.nansum(e*w,1)/np.maximum(np.nansum(w*~np.isnan(e),1),1e-9); ok=~np.isnan(off)&(~np.isnan(e)).any(1)
        L[at]=X[:,2]; SG[at]=X[:,3]; SL[at]=X[:,4]; G[at[ok]]=np.clip(G[at[ok]]+np.clip(dg[ok],-10,10),-34,30)
        for m in keys: G[first[m-21]:first[m-20]]-=N[m][2]-LEVEL[m]
        q=s
        for n,a in (('kPartialGain',G0+G*100),('kPartialLoss',L*100),('kSideGain',SG*100),('kSideLoss',SL*100)): q=put(n,np.clip(a,-32000,32000),q)
        s=q; open(T,'w').write(s); json.dump(dict(gain=G.round(2).tolist(),loss=L.round(3).tolist()),open('partials.json','w')); json.dump(dict(gain=SG.round(2).tolist(),loss=SL.round(3).tolist()),open('sides.json','w')); subprocess.run(['bash','mk.sh'],check=True)
