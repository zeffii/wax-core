import numpy as np, json; import compare as C; from compare import *; from plastic import between
from scipy.signal import fftconvolve, lfilter, butter, sosfilt
BANDS=np.array([60,500,1000,2000,4000,8000,14000]); CEN=np.sqrt(BANDS[1:]*BANDS[:-1])
def tail(gdb,t60,secs=1.6,seed=5):   # a diffuse tail, two uncorrelated ears; level and length by band
    n=int(secs*FS); rng=np.random.default_rng(seed); t=np.arange(n)/FS; out=np.zeros((n,2)); N=rng.standard_normal((n,2)); f=np.fft.rfftfreq(n,1/FS); X=np.fft.rfft(N,axis=0); lf=np.log2(np.maximum(f,20)); c=np.log2(CEN)
    edges=np.r_[lf.min()-1,c,lf.max()+1]
    for b in range(len(CEN)):   # overlapping bands that add to one
        w=np.clip(1-np.abs(lf-c[b])/(c[min(b+1,len(c)-1)]-c[b] if b<len(c)-1 else 1),0,1)*(lf>=c[b])+np.clip(1-(c[b]-lf)/((c[b]-c[b-1]) if b else 1),0,1)*(lf<c[b])
        if b==0: w=np.where(lf<c[0],1/(1+(35/np.maximum(f,1))**4),w)
        out+=np.fft.irfft(X*w[:,None],n,axis=0)*(10**(gdb[b]/20)*np.exp(-6.9*t/t60[b]))[:,None]
    on=np.minimum(1,t/.006)[:,None]; return out*on/np.sqrt(FS)
def air(y,D): s=y.sum(1); return y+np.stack([fftconvolve(s,D[:,c])[:len(y)] for c in(0,1)],1)
def phantom(m,force,amount=1.):   # the string stretches as it swings: the square of the swing, ringing at the string's lengthwise modes
    f0=440*2**((m-69)/12); s=sosfilt(butter(4,min(9000,.4*FS)/(FS/2),output='sos'),force); q=s*s; q=q-lfilter([1-np.exp(-2*np.pi*60/FS)],[1,-np.exp(-2*np.pi*60/FS)],q)
    out=.35*q; fl=min(5000*1./(2*length(m)),9000)   # steel carries sound at about 5000 m/s
    for k,g in((1,1.),(2,.7),(3,.5),(4,.35)):
        f=fl*k
        if f>14000: break
        w=2*np.pi*f/FS; r=np.exp(-np.pi*f/40/FS); out+=g*lfilter([(1-r*r)/2,0,-(1-r*r)/2],[1,-2*r*np.cos(w),r*r],q)*3
    return amount*out
P=dict(g=[-10.]*6,t=[1.,.9,1.,1.,.8,.6],ph=0.0)
def model2(m,vel,secs,off=None,P=P,D=None,raw=None):
    if raw is None: g=params(m,vel); f,h=render(m,g,secs)
    else: f,h=raw
    k=np.clip((m-62)/18,0,1); f=damp(f,off); y=mic(m,f+P['ph']*phantom(m,f),h,.3*k)*10**(-17/20); return air(y,tail(P['g'],P['t']) if D is None else D)
if __name__=='__main__':
    np.set_printoptions(precision=0,suppress=True,linewidth=170); ms=(45,54,60,69,84); cut=lambda y:(lambda e:y[max(0,np.argmax(e>.05*e.max())-96):])(np.abs(y).max(1))
    data=[]
    for m in ms:
        F,B=fitB(ref(m,13),m); f0=440*2**((m-69)/12); FB=C.FITS[m]['B'] if m in C.FITS else params(m,.5)['B']
        for v,l in((.25,4),(.81,13)): data.append((m,v,between(ref(m,l,4),F,B),render(m,params(m,v),4),(f0,FB)))
    for it in range(7):
        D=tail(P['g'],P['t']); E=[]
        for m,v,tg,raw,FB in data: E.append(tg-between(cut(model2(m,v,4,D=D,raw=raw)),*FB))
        E=np.array(E); soft=E[::2]; hard=E[1::2]
        if it<6:
            for b in range(6): P['g'][b]+=float(np.nanmedian(soft[:,b,0:3 if b<4 else 2]))*.8
            P['ph']=[0,0,.002,.004,.004,.004][min(it,5)] if it<3 else P['ph']*10**(.7*np.nanmedian(hard[:3,3:5,:2])/20)
        print(it,np.round(P['g'],1),'%.5f'%P['ph'],'soft err',np.nanmedian(soft[:,:,:3],0).round(0).tolist())
    print('soft',np.nanmedian(soft,0));print('hard',np.nanmedian(hard,0)); json.dump(P,open('halo.json','w'))
