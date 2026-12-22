# What the partial levels don't show: the sound between the partials, and how much each partial wavers.
import numpy as np; from compare import *
from scipy.signal import stft
np.set_printoptions(precision=0,suppress=True,linewidth=170)
def between(x,F,B,win=.12):   # energy away from the partials against energy on them, per band and time
    L=int(win*FS); f,t,S=stft(x.T,FS,nperseg=L,noverlap=L*3//4,window='blackmanharris',boundary=None); P=(abs(S)**2).sum(0); n=np.arange(1,400); fn=n*F*np.sqrt(1+B*n*n); fn=fn[fn<20000]
    d=np.abs(f[:,None]-fn[None]).min(1); on=d<4.2/win; rows=[]
    for a,b in((60,500),(500,1000),(1000,2000),(2000,4000),(4000,8000),(8000,14000)):
        k=(f>=a)&(f<b); off=k&~on
        rows.append([10*np.log10((P[off][:,np.argmin(abs(t-T))].mean()*k.sum()+1e-20)/(P[:,:3].sum(0).max())) if off.sum()>3 else np.nan for T in(.06,.15,.4,1.,2.5)])
    return np.array(rows)
if __name__=='__main__':
    for m in(45,60,69,84):
        for v,l in((.25,4),(.81,13)):
            r=ref(m,l,5); F,B=fitB(ref(m,13),m); y=model(m,v,5); e=np.abs(y).max(1); y=y[max(0,np.argmax(e>.05*e.max())-96):]
            a,b=between(r,F,B),between(y,440*2**((m-69)/12),B)
            print(m,'vel',v,'  (dB under the note; rows 60-500-1k-2k-4k-8k-14k, columns .06 .15 .4 1 2.5 s)'); print(np.hstack([a,np.full((6,1),np.nan),b]))
