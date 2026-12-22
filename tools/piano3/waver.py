import numpy as np; from halo import *; H=json.load(open('halo.json')); H['g'][5]=30.; P.update(H)
def wav(x,F,B):   # how far each strong partial strays from a smooth fall, dB rms, and how fast the first 0.3 s falls
    out=[];fall=[]
    for n in range(1,17):
        c=n*F*np.sqrt(1+B*n*n)
        if c>6000: break
        L=int(max(.05,3.5/F)*FS); w=np.hanning(L)/L*2; hop=int(.02*FS); t=np.arange(len(x)); X=x*np.exp(-2j*np.pi*c*t/FS)[:,None]
        e=np.array([np.sqrt(sum(abs((X[i:i+L,ch]*w).sum())**2 for ch in(0,1))) for i in range(int(.05*FS),int(3.2*FS)-L,hop)]); d=20*np.log10(e+1e-9)
        if d[:5].max()<-65: continue
        k=np.arange(len(d))*.02; r=d-np.polyval(np.polyfit(k,d,3),k); out.append(np.sqrt((r**2).mean())); fall.append((d[15]-d[0])/.3)
    return np.array(out),np.array(fall)
NEW=dict(own=.12,dB=.05,ds=.35,un=1.1)
def new(m,vel,secs,off=None):
    g=params(m,vel); g.update(NEW); g['side']*=.7; return model2(m,vel,secs,off,raw=render(m,g,secs))
if __name__=='__main__':
    np.set_printoptions(precision=1,suppress=True,linewidth=170)
    for m in(45,51,60,66,69,75):
        r=ref(m,10,4); F,B=fitB(ref(m,13),m); y=model2(m,.62,4); y=y[max(0,np.argmax(np.abs(y).max(1)>.05*np.abs(y).max())-96):]; f0=440*2**((m-69)/12)
        a,fa=wav(r,F,B); b,fb=wav(y,f0,C.FITS[m]['B'] if m in C.FITS else params(m,.5)['B']); print(m,'waver real %.1f model %.1f dB | early fall dB/s real %.0f model %.0f'%(np.median(a),np.median(b),np.median(fa),np.median(fb))); print('   ',a);print('   ',b)
