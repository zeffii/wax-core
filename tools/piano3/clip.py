from v3 import *
S=dict(drive=1.,spark=1.)
def weight(m): return np.clip((57-m)/14,0,1)          # full below the C of the bass, gone by A3
REFS={}
def refpeak(m):   # the peak of the string's force on this key when struck hard: what the clip is measured against
    if m not in REFS:
        g=params(m,.81); g.update(knobs(m)); f,h=render(m,g,.4); REFS[m]=np.percentile(np.abs(f),99.7)
    return REFS[m]
def soft(x):   # smooth, slightly lopsided: even harmonics too, as a string pressing on a bridge gives
    b=.18; return (np.tanh(x+b)-np.tanh(b))/(1-np.tanh(b)**2)
def clipped(m,f):
    w=weight(m); d=S['drive']*w
    if d<=0: return f,0*f
    r=refpeak(m)/d; up=resample_poly(f,4,1); y=resample_poly(soft(up/r)*r,1,4)[:len(f)]; hp=butter(3,5200/(FS/2),'high',output='sos')
    e=sosfilt(hp,y); n=np.arange(len(f))/FS; on=np.argmax(np.abs(f)>.02*np.abs(f).max())/FS
    sp=e*(.6+2.2*np.exp(-np.maximum(n-on,0)/.12))*S['spark']*w            # sparkle after the clip: bright at first, some of it stays
    return y,sp
def fourth(m,vel,secs,off=None):
    g=params(m,vel); g.update(knobs(m)); f,h=render(m,g,secs); k=np.clip((m-62)/18,0,1); f=damp(f,off); c,sp=clipped(m,f)
    y=bridge(m,mic(m,c+P['ph']*phantom(m,f)))+mic(m,sp)+mic(m,.3*k*h+thud(m,h,len(h))); y=y*10**(-17/20); return air(y,tail(P['g'],P['t']))
def crest(x): s=x[:int(.5*FS)]; return 20*np.log10(np.abs(s).max()/np.sqrt((s**2).mean()))
if __name__=='__main__':
    np.set_printoptions(precision=1,suppress=True,linewidth=170); K=[(m,v,l) for m in(27,33,39,45) for v,l in((.5,8),(.81,13))]; T=(.008,.03,.12,.6)
    R={k:trim(ref(k[0],k[2],2)) for k in K}; print('crest real',np.array([crest(R[k]) for k in K]))
    for d,s in((1,.5),(2,.8),(3.5,1.2)):
        S.update(drive=d,spark=s); C_=[];E=[]
        for k in K: y=trim(fourth(k[0],k[1],2)); r=R[k]; o=10*np.log10((y**2).sum()/(r[:len(y)]**2).sum()); C_.append(crest(y)); E.append(bandenv(y,T)-bandenv(r,T)-o)
        E=np.array(E); print('drive %.1f spark %.1f crest'%(d,s),np.array(C_),'\n   off by band, hard notes: 1.2-2.5k',E[1::2,4].mean(0),'2.5-5k',E[1::2,5].mean(0),'5-10k',E[1::2,6].mean(0),'| overall %.1f'%abs(E).mean(),flush=True)
