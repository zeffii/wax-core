# The stretch between the strike and the tail: how the tone blooms, fades and gathers.
from middle import *
ANCH=[33,54,72]; SH=dict(eq=[[0.]*5 for _ in ANCH],loss=[[0.]*5 for _ in ANCH],bloom=.9,length=.022,narrow=.5,short=.016,hib=.7,seed=3)
def at(m,tab): return np.array([np.interp(m,ANCH,[tab[i][b] for i in range(len(ANCH))]) for b in range(5)])
CL={}
def cluster(bloom,length,seed=11):   # the first reflections inside the case, under the lid: a dense burst that is over in some 60 ms. Fixed, so it cannot wobble.
    key=(bloom,length,seed)
    if key not in CL:
        n=int(.09*FS); rng=np.random.default_rng(seed); t=np.arange(n)/FS; e=(1-np.exp(-t/.006))*np.exp(-t/length); x=rng.standard_normal((n,3))*e[:,None]; x/=np.sqrt((x**2).sum(0)); sos=butter(1,(90/(FS/2),7000/(FS/2)),'band',output='sos'); CL[key]=bloom*sosfilt(sos,x,axis=0)
    return CL[key]
def eqh(db):
    c=np.r_[20,2**MIDC,12000]; g=np.r_[db[0],db,db[-1]]; G=10**(np.interp(np.log2(ff),np.log2(c),g)/20); cep=np.fft.irfft(np.log(G),NF); cep[1:NF//2]*=2; cep[NF//2+1:]=0; return np.fft.irfft(np.exp(np.fft.rfft(cep)),NF)[:4096]
def fifth(m,vel,secs,off=None):
    g=params(m,vel); g.update(knobs(m)); g['loss']=list(at(m,SH['loss'])); f,h=render(m,g,secs); k=np.clip((m-62)/18,0,1); f=damp(f,off); f=fftconvolve(f,eqh(at(m,SH['eq'])))[:len(f)]; c,sp=clipped(m,f)
    y=bridge(m,mic(m,c+P['ph']*phantom(m,f)))+mic(m,sp)+mic(m,.3*k*h+thud(m,h,len(h))); y=y*10**(-17/20)
    u=float(np.interp(m,[48,57],[0,np.pi/2])); C_=np.cos(u)*cluster(SH['bloom'],SH['length'],11)+np.sin(u)*cluster(SH['bloom'],SH['short'],3); M=y.sum(1)/2; Sd=(y[:,0]-y[:,1])/2
    co=fftconvolve(M,C_[:,0])[:len(M)]; w1=fftconvolve(M,C_[:,1])[:len(M)]; w2=fftconvolve(Sd,C_[:,2])[:len(M)]
    co=co*float(np.interp(m,[40,54,66],[1,.75,SH.get('hib',1.)])); M2=M*.8+co; S2=Sd*.8+w2+.6*w1*np.exp(-np.arange(len(M))/FS/.15)          # wide at first, gathering as it rings
    lo=sosfilt(butter(1,260/(FS/2),output='sos'),S2); grow=1-np.exp(-np.arange(len(M))/FS/.25); S2=S2+np.clip((48-m)/12,0,1)*.7*w1*np.exp(-np.arange(len(M))/FS/.12); S2=(S2-SH['narrow']*grow*lo*np.clip((60-m)/18,0,1))*float(np.interp(m,[58,72],[1,.62]))
    return air(np.stack([M2+S2,M2-S2],1),tail(P['g'],P['t']))
import os
if os.path.exists('shape.json') and __name__!='__main__': SH.update(json.load(open('shape.json')))
if __name__=='__main__':
    np.set_printoptions(precision=1,suppress=True,linewidth=190); G=[(27,33,39),(48,54,60),(66,72,78)]; REAL={}
    for ks in G:
        for m in ks:
            F,B=fitB(ref(m,13),m)
            for v,l in((.5,8),(.75,12)): r=trim(ref(m,l,3)); a=env(r); REAL[m,v]=(a-a.max(),cen(r),cor(r),rises(r,F,B).mean(0))
    e_=slice(2,7); l_=slice(9,12)
    for it in range(6):
        rep=[]
        for i,ks in enumerate(G):
            D=[];Z=[];R1=[];R2=[];C1=[];C2=[]
            for m in ks:
                for v in(.5,.75):
                    a,z,c_,ri=REAL[m,v]; y=trim(fifth(m,v,3)); b=env(y); b-=b.max(); ok=a>-50; D.append(np.where(ok,b-a,np.nan)); Z.append((z,cen(y))); C1.append(c_);C2.append(cor(y)); R1.append(ri);R2.append(rises(y,440*2**((m-69)/12),params(m,.6)['B']).mean(0))
            D=np.nanmean(D,0); early=np.nanmean(D[:,e_],1); slope=(np.nanmean(D[:,l_],1)-early)/.42
            rep.append((np.nanmean(abs(D)),np.mean(R1,0),np.mean(R2,0),np.mean([z[0] for z in Z],0)[[2,6,9,12]],np.mean([z[1] for z in Z],0)[[2,6,9,12]],100*np.mean(C1,0)[[1,4,8,12]],100*np.mean(C2,0)[[1,4,8,12]]))
            if it<5:
                for b in range(5):
                    if (i==2 and b<2) or (i==1 and b<1) or not np.isfinite(early[b]+slope[b]): continue
                    SH['eq'][i][b]=float(np.clip(SH['eq'][i][b]-.7*early[b],-16,8)); SH['loss'][i][b]=float(np.clip(SH['loss'][i][b]+.6*slope[b]/8.7,-.35 if b<3 else -.1,6))
        if it==1: 
            r1=np.mean([q[1][0] for q in rep]); r2=np.mean([q[2][0] for q in rep]); print('peak times',r1,r2)
        print(it,'mean abs dB',[round(float(q[0]),1) for q in rep],flush=True)
    for q,n in zip(rep,('low','mid','high')): print(n,'| loudest at/fall real',q[1],'model',q[2],'\n   centre Hz at 30,130,350,1000 ms real',q[3],'model',q[4],'\n   L/R corr at 20,65,250,1000 ms real',q[5],'model',q[6])
    print(SH); json.dump(SH,open('shape.json','w'))
