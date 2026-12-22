import numpy as np, sys, json, os, subprocess
from scipy.optimize import differential_evolution, minimize
from ana import *; import p3; from p3 import *
HF=np.load('board3.npz')['H']
m=int(sys.argv[1]); a_=np.clip((m-54)/24,0,1); le=lambda lo,hi:lo*(1-a_)+hi*a_; KN=dict(own=le(.12,.07),dB=le(.05,.008),ds=le(.35,.4),un=le(1.1,.8)); layers=[3,8,13]; T=((.03 if m>65 else .06),.15,.4,.9,1.8,3.5)
xs=[ref(m,l) for l in layers]; F,B=fitB(xs[2],m); R=[partials(x,F,B,60,T) for x in xs]; nz=[partials(x,F*1.0,B,60,(7.,))[:,0] for x in xs]
top=[max(r[:6,1]) for r in R]
def oscs(g):   # the vectorised twin of p3.oscillators
    f0=440*2**((m-69)/12); L=length(m); u=mu(m); Z=u*2*L*f0; ns=nstr(m)
    rng=np.random.default_rng(g['seed']); det=np.array({1:[0.],2:[-.5,.5],3:[-.55,.1,.5]}[ns])*g['det']+(.1*g['det'])*rng.standard_normal(ns)*(ns>1)
    strike=np.array({1:[1.],2:[1.,.93],3:[1.,.95,.9]}[ns])*(1+g['un']*np.array([.5,-.2,-.6])[:ns]); strike=strike/strike.mean()
    n=np.arange(1,700); fn=n*f0*np.sqrt((1+B*n*n)/(1+B)); n=n[fn<17000]; fn=fn[fn<17000]
    sg=g['b1']*np.sqrt(f0/262)**.5+g['b3']*fn**2+g['b2']*fn; i=fn/DF; k=i.astype(int); Y=(ADM[m-21,k]*(1-i+k)+ADM[m-21,k+1]*(i-k))*g['Yk']
    jr=np.random.default_rng(1000+int(m)); jit=jr.standard_normal((700,3)); dbs=jr.standard_normal(3); own=g['own']*jit[n%700][:,:ns]+865*g['dB']*B*(n*n)[:,None]*dbs[None,:ns]; w=2*np.pi*fn[:,None]*2**((det*g['ds']+own)/1200); A=-2*f0*Z*Y[:,None,None]*np.ones((ns,ns))+np.einsum('ni,ij->nij',1j*w-sg[:,None],np.eye(ns))
    lam,V=np.linalg.eig(A); Vi=np.linalg.inv(V); sh=np.sin(np.pi*n*g['pos'])*np.sinc(n*g['wide']/L); b=strike[None]*sh[:,None]*2/(u*L)/ns; sn=(-1.)**n
    p=np.einsum('nij,nj->ni',Vi,b); q=np.einsum('ni,nij->nj',strike[None]/ns*sh[:,None],V); r=-1j*Z*sn[:,None]*V.sum(1)
    l2=1j*w*2**(.4/1200)-(sg+2*f0*Z*.06*abs(Y))[:,None]
    return n,fn,np.concatenate([lam,l2],1),np.concatenate([p,b*g['side']],1),np.concatenate([q,0*b],1),np.concatenate([r,-Z*sn[:,None]*g['side']*np.ones(ns)],1)
def levels(g):
    n,fn,l,p,q,r=oscs(g); o=np.stack([l.real,l.imag,p.real,p.imag,q.real,q.imag,r.real,r.imag],-1).reshape(-1,8); tag='/tmp/f%d'%os.getpid()
    np.concatenate([[len(o),.03,g['Mh'],g['K'],g['p'],g['v'],g['hy'],0],o.ravel()]).astype('f8').tofile(tag); subprocess.run(['./strings',tag,tag+'o',tag+'s'],capture_output=True)
    d=np.fromfile(tag+'s','f4'); N=len(o); s=(d[1:N+1]+1j*d[N+1:2*N+1]).reshape(l.shape); t0=d[0]/FS; cnt=min(60,len(R[0])); EQb=10**(np.clip((44-m)/5,0,1)*np.interp(np.log2(np.maximum(fn[:cnt],20)),np.log2([60,200,400,800,1300,2500,5000,7500,12000]),[0,-1,-5,-8,-5,-4,-2,4,8])/20); hh=EQb*np.abs(HF[m-21][:,np.round(fn[:cnt]/DF).astype(int)])**2
    out=[]
    for tt in T:
        ts=tt-t0+.002+np.linspace(-.05,.05,7)*min(1,tt/.1); e=np.einsum('nj,njt->nt',(s*r)[:cnt],np.exp((l[:cnt]-2j*np.pi*fn[:cnt,None])[:,:,None]*np.maximum(ts,0))); w=np.hanning(9)[1:-1]; out.append(10*np.log10(((np.abs((e*w).sum(1))/w.sum())**2)*hh.sum(0)/4+1e-30))
    return np.array(out).T,o
def smooth(a): k=np.array([.25,.5,.25]) if len(a)<16 else np.array([.1,.2,.4,.2,.1]); pad=len(k)//2; P=10**(np.pad(a,((pad,pad),(0,0)),'edge')/10); return 10*np.log10(np.stack([np.convolve(P[:,j],k,'valid') for j in range(a.shape[1])],1))
names=['b1','b2','b3','det','Mh','K','p','pos','side','Yk','v0','v1','v2']; base=voice(m); OFF=-17.0
lo=np.log([.02,1e-6,1e-10,.15,base['Mh']*.6,base['K']*.05,2.1,base['pos']*.8,.05,.5,.25,.7,1.6]); hi=np.log([1.5,2e-3,3e-7,2.2,base['Mh']*1.5,base['K']*20,3.6,base['pos']*1.2,.5,2.5,1.4,3.,6.])
RS=[smooth(r) for r in R]; 
def gof(x,l): d=dict(zip(names,np.exp(x))); g=voice(m,dict(B=B,**{k:d[k] for k in names[:10]})); g['v']=d['v%d'%l]; g.update(KN); return g
PR=dict(Mh=(np.interp(m,[21,33,51,60,69,84,96],[.0135,.0125,.0105,.0088,.0078,.0055,.0038]),.12),p=(np.interp(m,[21,51,69,96],[2.25,2.3,2.6,3.2]),.04),Yk=(1.,.3),det=(.45,.5),side=(.18,.4),pos=(np.interp(m,[21,60,84,96],[.123,.122,.085,.075]),.06),v0=(1.08,.15),v1=(1.95,.15),v2=(3.1,.15),b1=(np.interp(m,[21,60,96],[.05,.2,.5]),.8),b2=(3e-5,1.2))
def prior(x): return sum(((xi-np.log(PR[k][0]))/PR[k][1])**2 for k,xi in zip(names,x) if k in PR)*.05
def cost(x,full=False):
    mm=[levels(gof(x,l))[0] for l in range(3)]; c=0; ws=0; diffs=[]
    S=[smooth(a) for a in mm]; off=OFF if OFF is not None else np.median(np.concatenate([(RS[l][:8,1]-S[l][:8,1])[RS[l][:8,1]>top[l]-25] for l in range(3)]))
    for l in range(3):
        n=min(len(S[l]),len(RS[l])); D=S[l][:n]+off-RS[l][:n]; floor=nz[l][:n,None]+8; W=(RS[l][:n]>floor)*np.array([.7,1,1,1,.8,.6])/np.sqrt(1+np.arange(n)/8)[:,None]*(RS[l][:n]>top[l]-75)
        c+=(W*np.minimum(np.abs(D),25)).sum(); ws+=W.sum(); diffs.append(D)
    c/=ws; return (c,off,diffs) if full else c+prior(x)
if __name__=='__main__':
    r=differential_evolution(cost,list(zip(lo,hi)),popsize=6,maxiter=40,x0=np.clip([np.log(PR[k][0]) if k in PR else (a+b)/2 for k,a,b in zip(names,lo,hi)],lo,hi),seed=2,tol=1e-4,polish=False); c,off,D=cost(r.x,True)
    g={k:float(v) for k,v in zip(names,np.exp(r.x))}; json.dump(dict(B=B,f0=F,off=off,cost=c,par=g),open('nfit%d.json'%m,'w'))
    print(m,'cost %.2f dB'%c,'off %.1f'%off,{k:float('%.3g'%v) for k,v in g.items()},flush=True)
