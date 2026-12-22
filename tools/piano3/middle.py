from clip import *
S.update(drive=1.,spark=.5)
TM=np.array([.01,.02,.03,.045,.065,.09,.13,.18,.25,.35,.5,.7,1.,1.4])
BS=((40,150),(150,400),(400,1000),(1000,2500),(2500,6000))
def env(x,win=.02):
    o=[]
    for a,b in BS:
        y=sosfiltfilt(butter(3,(a/(FS/2),b/(FS/2)),'band',output='sos'),x,axis=0); W=np.hanning(int(max(win,1.5/a)*FS)); p=np.convolve((y**2).sum(1),W/W.sum(),'same'); o.append([10*np.log10(p[int(t*FS)]+1e-13) for t in TM])
    return np.array(o)
def cor(x): return np.array([np.corrcoef(x[max(0,int((t-.02)*FS)):int((t+.03)*FS)].T)[0,1] for t in TM])
def cen(x):
    o=[]
    for t in TM: s=x[max(0,int((t-.02)*FS)):int((t+.03)*FS)]; Z=(abs(np.fft.rfft(s*np.hanning(len(s))[:,None],8192,axis=0))**2).sum(1); f=np.fft.rfftfreq(8192,1/FS); o.append(np.exp((Z*np.log(np.maximum(f,30))).sum()/Z.sum()))
    return np.array(o)
def rises(x,F,B,N=14):   # when each partial is at its loudest (ms), and how it has fallen 100 and 300 ms after
    o=[]
    for n in range(1,N+1):
        c=n*F*np.sqrt(1+B*n*n)
        if c>5000: break
        L=int(max(.016,2./F)*FS); h=np.hanning(L)/L*2; t=np.arange(int(.9*FS))/FS; X=x[:len(t)]*np.exp(-2j*np.pi*c*t)[:,None]; e=np.sqrt(sum(abs(np.convolve(X[:,ch],h,'same')[::96])**2 for ch in(0,1))); k=np.argmax(e[:200]); d=20*np.log10(e+1e-9)
        if d[k]>-70: o.append((k*2,d[k]-d[min(len(d)-1,k+50)],d[k]-d[min(len(d)-1,k+150)]))
    return np.array(o)
if __name__=='__main__':
    np.set_printoptions(precision=0,suppress=True,linewidth=190); print('ms ',TM*1000)
    G=dict(low=(27,33,39),mid=(48,54,60),high=(66,72,78))
    for name,ks in G.items():
        A=[];Bv=[];ca=[];cb=[];za=[];zb=[];ra=[];rb=[]
        for m in ks:
            for v,l in((.5,8),(.75,12)):
                r=trim(ref(m,l,3)); y=trim(fourth(m,v,3)); F,B=fitB(ref(m,13),m); a,b=env(r),env(y); a-=a.max();b-=b.max(); A.append(a);Bv.append(b); ca.append(cor(r));cb.append(cor(y));za.append(cen(r));zb.append(cen(y)); ra.append(rises(r,F,B).mean(0)); rb.append(rises(y,440*2**((m-69)/12),params(m,.6)['B']).mean(0))
        print('==',name,'| bands 40-150-400-1k-2.5k-6k: real shape (own peak = 0), then model minus real'); a=np.mean(A,0);b=np.mean(Bv,0)
        print(a); print(b-a); print('centre Hz real',np.mean(za,0),'\n         model',np.mean(zb,0)); print('L/R corr real x100',100*np.mean(ca,0),'\n             model',100*np.mean(cb,0)); print('partials: loudest at ms / fallen after 100 ms / 300 ms: real',np.mean(ra,0),'model',np.mean(rb,0))
