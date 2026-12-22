# The soundboard of a grand, simulated once: a spruce plate with ribs and two bridges, solved for its modes, and the pressure it makes
# at two microphones over it. Writes, for each key: the bridge's admittance (what the string feels) and an impulse response per
# microphone (force on the bridge -> pressure).
import numpy as np, time
from scipy import sparse as sp
from scipy.linalg import eigh
from scipy.interpolate import PchipInterpolator, CubicSpline
from matplotlib.path import Path
rng=np.random.default_rng(3); t0=time.time()
FS=48000; NFFT=1<<15
# keyboard frame: X from the bass side to the treble, Y from the keys to the tail (m)
outline=np.array([(0,0),(1.42,0),(1.43,.35),(1.36,.68),(1.18,.98),(1.0,1.22),(.86,1.45),(.72,1.66),(.52,1.8),(.25,1.84),(.05,1.78),(0,1.65)])
def lengthOf(m): return np.exp(PchipInterpolator([21,33,40,45,48,60,72,84,96,108],np.log([1.42,1.30,1.16,1.24,1.12,.66,.34,.18,.095,.052]))(m))
def bridgeAt(m):
    m=np.asarray(m,float)
    Xt=.06+(m-21)/87*1.28; tre=np.stack([Xt-.02,.27+lengthOf(m)],-1)
    u=(m-21)/19; bas=np.stack([.24+.34*u,1.66-.12*u],-1)
    return np.where((m<41)[...,None],bas,tre)
# plate frame: x along the grain (36 degrees off the spine)
ang=np.deg2rad(90-36); G=np.array([np.cos(ang),np.sin(ang)]); C=np.array([-np.sin(ang),np.cos(ang)])
toP=lambda q:np.stack([q@G,q@C],-1); toK=lambda p:p[...,:1]*G+p[...,1:]*C
h=.0165; o=toP(outline); lo=o.min(0)-h; n=np.ceil((o.max(0)-lo)/h).astype(int)+2
gx,gy=np.meshgrid(lo[0]+h*np.arange(n[0]),lo[1]+h*np.arange(n[1]),indexing='ij'); P=np.stack([gx,gy],-1).reshape(-1,2)
inside=Path(o).contains_points(P,radius=-1e-6) | Path(o).contains_points(P); idx=-np.ones(len(P),int); idx[inside]=np.arange(inside.sum()); N=inside.sum(); Q=P[inside]
print('nodes',N)
def pick(p):   # bilinear reading of the plate at points p, as a sparse matrix
    f=(p-lo)/h; i=np.floor(f).astype(int); a=f-i; r=[];c=[];v=[]
    for dx in(0,1):
        for dy in(0,1):
            k=(i[:,0]+dx)*n[1]+i[:,1]+dy; w=(a[:,0] if dx else 1-a[:,0])*(a[:,1] if dy else 1-a[:,1]); ok=(k>=0)&(k<len(P)); kk=np.where(ok,k,0); g=ok&(idx[kk]>=0)&(w>0)
            r.append(np.nonzero(g)[0]);c.append(idx[kk[g]]);v.append(w[g])
    return sp.csr_matrix((np.concatenate(v),(np.concatenate(r),np.concatenate(c))),shape=(len(p),N))
grid=pick(P)
def sh(dx,dy): return pick(P+h*np.array([dx,dy]))
I=grid; Dxx=(sh(1,0)-2*I+sh(-1,0))/h**2; Dyy=(sh(0,1)-2*I+sh(0,-1))/h**2; Dxy=(sh(.999999,.999999)-sh(0,.999999)-sh(.999999,0)+I)/h**2
# spruce; the plate thins towards the rim
thick=.0088-.0022*np.clip(1-np.min(np.linalg.norm(P[:,None]-np.concatenate([np.linspace(o[i],o[(i+1)%len(o)],40) for i in range(len(o))])[None],axis=2),1)/.35,0,1)
E1,E2,Gs,nu,rho=11.5e9,.75e9,.75e9,.3,400.
W=lambda d:sp.diags(d*h*h)
D1=E1*thick**3/12;D2=E2*thick**3/12;Dk=Gs*thick**3/12
K=Dxx.T@W(D1)@Dxx+Dyy.T@W(D2)@Dyy+nu*(Dxx.T@W(D2)@Dyy+Dyy.T@W(D2)@Dxx)+4*Dxy.T@W(Dk)@Dxy
M=sp.diags((rho*thick*h*h)[inside]+.35*h*h)   # and the air that moves along
def beam(pts,EI,mass,GJ=0):   # a stiff bar glued along a line
    global K,M
    d=np.r_[0,np.cumsum(np.linalg.norm(np.diff(pts,axis=0),axis=1))]; s=np.arange(0,d[-1],h/2); f=CubicSpline(d,pts) if len(pts)>2 else (lambda q:pts[0]+(pts[1]-pts[0])*(np.asarray(q)/d[-1])[:,None])
    p=f(s); e=1.5*h; t=np.gradient(p,axis=0); t/=np.linalg.norm(t,axis=1)[:,None]
    m=pick(p); B=(pick(p+e*t)-2*m+pick(p-e*t))/e**2; ds=h/2
    if np.ndim(EI): EI=np.interp(s/d[-1],np.linspace(0,1,len(EI)),EI)
    else: EI=np.full(len(s),EI)
    K=K+B.T@sp.diags(EI*ds)@B; M=M+m.T@m*(mass*ds)
xs=np.arange(lo[0]+.07,lo[0]+n[0]*h,.125)
for x in xs:   # ribs, across the grain; no two quite alike
    yy=Q[np.abs(Q[:,0]-x)<h*.6][:,1]
    if len(yy)<6: continue
    a,b=yy.min(),yy.max(); e=1.0e10*.024*.0235**3/12*3.2*(1+.12*rng.standard_normal())   # (glued to the plate: stiffer than alone)
    prof=np.array([.15,.6,1,1,1,1,.6,.15])*e; beam(np.array([[x,a],[x,b]]),prof,.24)
beam(toP(bridgeAt(np.linspace(41,108,14))),np.linspace(1500,500,12),.75); beam(toP(bridgeAt(np.linspace(21,40.9,5))),1400.,.75)
print('assembled',time.time()-t0,flush=True)
Md=M.toarray(); Kd=K.toarray(); lam,V=eigh(Kd,Md,overwrite_a=True,overwrite_b=True,driver='gvd',check_finite=False); f=np.sqrt(np.maximum(lam,0))/2/np.pi
print('modes',time.time()-t0,'first',f[:10].round(0),'below 1k:',(f<1000).sum(),'below 4k:',(f<4000).sum(),flush=True)
keep=f<11000; f=f[keep];V=V[:,keep]; w=2*np.pi*f
zeta=(.011+.007*np.sqrt(f/1000)*(f<1e9))*np.exp(.25*rng.standard_normal(len(f))); zeta=np.minimum(zeta,.03)
keys=np.arange(21,109); bp=toP(bridgeAt(keys)); phi=(pick(bp)@V)    # keys x modes
om=2*np.pi*np.fft.rfftfreq(NFFT,1/FS)
# pressure at the microphones for each mode: the Rayleigh integral, on a coarse grid of frequencies with the travel time taken out
mics=np.array([(.38,.95,.36),(1.02,.55,.36)]); QK=toK(Q); cair=343.
co=np.arange(0,NFFT//2+1,16); wc=om[co]; Rad=[]
for m in mics:
    r=np.sqrt(((QK-m[:2])**2).sum(1)+m[2]**2); r0=m[2]
    g=np.exp(-1j*np.outer(r-r0,wc)/cair)/r[:,None]*(1.2*h*h/(2*np.pi))
    Rad.append((V.T@g.real)+1j*(V.T@g.imag))     # modes x coarse freqs; times acceleration
print('radiation',time.time()-t0,flush=True)
adm=np.zeros((len(keys),len(om)),complex); H=np.zeros((len(keys),2,len(om)),complex)
frac=(np.arange(len(om))/16); i0=np.minimum(frac.astype(int),len(co)-2); a=frac-i0
for b in range(0,len(om),512):
    s=slice(b,min(b+512,len(om))); ww=om[s]
    res=1/(w[:,None]**2-ww[None]**2+2j*zeta[:,None]*w[:,None]*ww[None])   # modes x freqs
    adm[:,s]=(phi**2)@(1j*ww*res)
    for q in(0,1):
        R=Rad[q][:,i0[s]]*(1-a[s])+Rad[q][:,i0[s]+1]*a[s]; H[:,q,s]=phi@(-ww**2*res*R)
# what lies above the last mode kept, roughly: a plate that is just very big
tail=1/(1+(om/2/np.pi/9000)**8); H*=tail*(1/(1+(25/np.maximum(om/2/np.pi,1))**4))
ir=np.fft.irfft(H,NFFT)[:,:,:24000]; ir=np.roll(ir,0); ir*=np.r_[np.ones(18000),np.hanning(12000)[6000:]]
iw=np.minimum((w/om[1]/16).astype(int),len(co)-2); aw=w/om[1]/16-iw; n_=np.arange(len(w)); Rn=np.stack([Rq[n_,iw]*(1-aw)+Rq[n_,iw+1]*aw for Rq in Rad],1); np.savez('modes.npz',f=f,zeta=zeta,phi=phi,R=Rn); print('phi',phi.shape)
if 0: np.savez('board.npz',adm=adm.astype('c8'),H=H.astype('c8'),ir=ir.astype('f4'),keys=keys,f=f)
print('done',time.time()-t0)
for k in(33,51,60,69,84): Y=adm[k-21]; print(k,'mean |Y| 100-1k %.2e, 1k-5k %.2e'%(abs(Y[68:683]).mean(),abs(Y[683:3413]).mean()),'Re min/max',Y.real[68:3413].min(),Y.real[68:3413].max())
