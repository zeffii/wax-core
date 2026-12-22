from waver import *
from scipy.signal import butter, sosfiltfilt
import compare as C
def trim(y): return y[max(0,np.argmax(np.abs(y).max(1)>.05*np.abs(y).max())-96):]
def beats(x,F,B,n,T=2.0):   # strongest companion line beside partial n: how far off (Hz) and how strong (dB), within 12 Hz
    c=n*F*np.sqrt(1+B*n*n); s=x[int(.04*FS):int((.04+T)*FS)].copy(); t=np.arange(len(s))/FS
    e=s*np.exp(-2j*np.pi*c*t)[:,None]; L=int(.004*FS)*4; e=np.stack([np.convolve(e[:,ch],np.hanning(L)/np.hanning(L).sum(),'same')[::96] for ch in(0,1)],1); a=np.sqrt((abs(e)**2).sum(1)); d=20*np.log10(a+1e-9); k=np.arange(len(d))*96/FS
    m=(d>d.max()-45); d=d[m];k=k[m]; r=d-np.polyval(np.polyfit(k,d,4),k); R=np.abs(np.fft.rfft(r*np.hanning(len(r)),4096)); fq=np.fft.rfftfreq(4096,96/FS); q=(fq>.7)&(fq<20); return fq[q][np.argmax(R[q])],np.sqrt((r**2).mean())
def bandenv(x,times,win=.008):
    bs=((40,120),(120,300),(300,600),(600,1200),(1200,2500),(2500,5000),(5000,10000)); o=[]
    for a,b in bs:
        y=sosfiltfilt(butter(3,(a/(FS/2),b/(FS/2)),'band',output='sos'),x,axis=0); p=(y**2).sum(1); W=max(int(win*FS),int(1.2/a*FS)) ; p=np.convolve(p,np.ones(W)/W,'same'); o.append([10*np.log10(p[int(T*FS)]+1e-12) for T in times])
    return np.array(o)
if __name__=='__main__':
    np.set_printoptions(precision=0,suppress=True,linewidth=180)
    print('HIGH: per partial 1..5  beat rate Hz / waver dB')
    for m in(66,69,72,75,78,81,84,87,90):
        r=ref(m,10,3); F,B=fitB(ref(m,13),m); f0=440*2**((m-69)/12); g=params(m,.62); y0=trim(model(m,.62,3)); y=trim(new(m,.62,3))
        f=lambda x,F_,B_:' '.join('%4.1f/%3.1f'%beats(x,F_,B_,n) for n in range(1,6) if n*F_<7000)
        print(m,'real  ',f(r,F,B));print('   before',f(y0,f0,g['B']));print('   now   ',f(y,f0,g['B']))
    T=(.003,.008,.015,.03,.06,.12,.25,.6); print('LOW: band level by time',T,' rows 40-120-300-600-1.2k-2.5k-5k-10k;  real | now minus real | now without phantom minus real')
    for m in(27,33,39,45):
        for v,l in((.5,8),(.81,13)):
            r=ref(m,l,2); a=bandenv(r,T); y=trim(new(m,v,2)); ph=P['ph']; P['ph']=0; z=trim(new(m,v,2)); P['ph']=ph
            n=np.full((7,1),np.nan); o=10*np.log10((y[:48000]**2).sum()/(r[:48000]**2).sum()); print(m,v,'loudness diff %.0f'%o); print(np.hstack([a,n,bandenv(y,T)-a-o,n,bandenv(z,T)-a-o]))
