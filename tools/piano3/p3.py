import numpy as np, subprocess, os
from scipy.signal import fftconvolve
from scipy.interpolate import PchipInterpolator
from scipy.io import wavfile
FS=48000; bd=np.load(''+('board2' if os.environ.get('PV')=='old' else 'board3')+'.npz'); ADM=bd['adm']; IR=bd['ir']; DF=FS/(1<<15)
interp=lambda xs,ys:(lambda m,f=PchipInterpolator(xs,np.log(ys)):float(np.exp(f(m))))
length=interp([21,33,40,45,48,60,72,84,96,108],[1.42,1.30,1.16,1.24,1.12,.66,.34,.18,.095,.052])
mu=interp([21,28,33,40,41,48,60,72,84,96,108],[.20,.12,.070,.034,.0125,.0095,.0068,.0060,.0052,.0044,.0039])     # kg/m
nstr=lambda m:1 if m<29 else 2 if m<41 else 3
MIDC=np.log2([80,250,640,1600,3900])
def voice(m,over={}):
    g=dict(B=None,b1=.12,b3=2.0e-7,det=1.0,Mh=interp([21,48,60,84,108],[.0105,.0085,.0075,.0058,.0045])(m),K=interp([21,36,60,84,96],[4e8,1.2e9,6e9,3e11,2e12])(m),
      p=float(np.interp(m,[21,36,60,96],[2.3,2.35,2.6,3.1])),v=2.,hy=-0.0,pos=float(np.interp(m,[21,60,84,108],[.122,.118,.09,.06])),wide=.011,side=.2,Yk=1.,seed=int(m),own=0.,dB=0.,ds=1.,un=0.,loss=[0.]*5)
    g.update(over); return g
def oscillators(m,g):
    f0=440*2**((m-69)/12); L=length(m); u=mu(m); Z=u*2*L*f0; ns=nstr(m); B=g['B']; rng=np.random.default_rng(g['seed'])
    det=np.array({1:[0.],2:[-.5,.5],3:[-.55,.1,.5]}[ns])*g['det']+(.1*g['det'])*rng.standard_normal(ns)*(ns>1)
    jr=np.random.default_rng(1000+int(m)); jit=jr.standard_normal((700,3)); dbs=jr.standard_normal(3)-.0; strike=np.array({1:[1.],2:[1.,.93],3:[1.,.95,.9]}[ns])*(1+g['un']*np.array([.5,-.2,-.6])[:ns]); strike/=strike.mean(); out=[]; base=1/np.sqrt(1+B); n=0
    while True:
        n+=1; fn=n*f0*np.sqrt(1+B*n*n)*base
        if fn>17000: break
        sg=g['b1']*np.sqrt(f0/262)**.5+g['b3']*fn**2*1.0+g.get('b2',0)*fn+np.interp(np.log2(fn),MIDC,g['loss'],left=g['loss'][0],right=g['loss'][-1])
        i=fn/DF; Y=(ADM[m-21,int(i)]*(1-i%1)+ADM[m-21,int(i)+1]*(i%1))*g['Yk']
        own=g['own']*jit[n%700]+865*g['dB']*B*n*n*dbs; w=2*np.pi*fn*2**((det*g['ds']+own[:ns])/1200); A=np.diag(1j*w-sg)-2*f0*Z*Y*np.ones((ns,ns))
        lam,V=np.linalg.eig(A); Vi=np.linalg.inv(V)
        shape=np.sin(np.pi*n*g['pos'])*np.sinc(n*g['wide']/L/1.); b=strike*shape*2/(u*L)/ns      # force shared between the strings
        p=Vi@b; q=(strike/ns*shape)@V; r=-1j*Z*(-1)**n*np.ones(ns)@V                 # Im z -> Re(-j z)
        for j in range(ns): out.append((lam[j].real,lam[j].imag,p[j].real,p[j].imag,q[j].real,q[j].imag,r[j].real,r[j].imag))
        if g['side']>0:       # the strings' sideways swing: the bridge hardly gives that way, so it rings on
            for j in range(ns):
                l=1j*w[j]*2**(.4/1200)-sg-2*f0*Z*.06*abs(Y); out.append((l.real,l.imag,b[j]*g['side'],0,0,0,0,-Z*(-1)**n*g['side']))
    return np.array(out)
def render(m,g,secs=6,exe='strings',quiet=True):
    o=oscillators(m,g); tag='/tmp/p3_%d'%os.getpid()
    np.concatenate([[len(o),secs,g['Mh'],g['K'],g['p'],g['v'],g['hy'],0],o.ravel()]).astype('f8').tofile(tag+'.in')
    r=subprocess.run([''+exe,tag+'.in',tag+'.out'],capture_output=True,text=True)
    if not quiet: print(m,r.stderr.strip())
    x=np.fromfile(tag+'.out','f4').reshape(-1,2).astype(float); return x[:,0],x[:,1]
def mic(m,force,ham=None,knock=0.):
    x=force+(knock*ham if ham is not None else 0); return np.stack([fftconvolve(x,IR[m-21,c])[:len(x)] for c in(0,1)],1)
