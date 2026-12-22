# Piano 3, third version: calmer unisons up high, the action's thud ahead of the string down low, and a bass bridge of its own.
from ears import *
P['g']=[-12.,-12.,-6.,-6.,-4.,26.]
Q=dict(un_hi=.8,ds=.4,own_hi=.07,dB_hi=.008,kb=.35,eqb=1.,pre=.0)
def knobs(m):
    a=np.clip((m-54)/24,0,1); lerp=lambda lo,hi:lo*(1-a)+hi*a
    return dict(own=lerp(.12,Q['own_hi']),dB=lerp(.05,Q['dB_hi']),ds=lerp(float(np.interp(m,[40,54],[1.3,.35])),Q['ds']),un=lerp(1.1,Q['un_hi']))
NF=1<<16; ff=np.maximum(np.fft.rfftfreq(NF,1/FS),20)
BASS=np.array([[60,0],[200,-1],[400,-5],[800,-10],[1300,-5],[2500,-5],[3500,-6],[5000,-2],[7500,4],[12000,8]],float)
def bridge(m,y):   # the bass bridge stands on a shelf that gives less in the middle of the range
    a=np.clip((44-m)/5,0,1)*Q['eqb']
    if a<=0: return y
    G=10**(a*np.interp(np.log2(ff),np.log2(BASS[:,0]),BASS[:,1])/20); cep=np.fft.irfft(np.log(G),NF); cep[1:NF//2]*=2; cep[NF//2+1:]=0; h=np.fft.irfft(np.exp(np.fft.rfft(cep)),NF)[:4096]   # minimum phase: no smear ahead of the attack
    return np.stack([fftconvolve(y[:,c],h)[:len(y)] for c in(0,1)],1)
def thud(m,ham,n):   # the key and action hitting the frame as the hammer lands: heard through the board before the string's wave gets there
    w=np.clip((56-m)/16,0,1); lp=sosfilt(butter(2,500/(FS/2),output='sos'),ham[:n]); return Q['kb']*w*lp
def third(m,vel,secs,off=None,raw=None):
    if raw is None: g=params(m,vel); g.update(knobs(m)); raw=render(m,g,secs)
    f,h=raw; k=np.clip((m-62)/18,0,1); f=damp(f,off); y=bridge(m,mic(m,f+P['ph']*phantom(m,f)))+mic(m,.3*k*h+thud(m,h,len(h))); y=y*10**(-17/20); return air(y,tail(P['g'],P['t']))
def pitchwob(x,F,B):   # how much the pitch of the first partials wobbles, in cents, weighed by level: what the ear calls chorus
    s=0;w=0
    for n in range(1,5):
        c=n*F*np.sqrt(1+B*n*n); t=np.arange(len(x))/FS; L=int(.02*FS); h=np.hanning(L)/L*2; e=np.stack([np.convolve(x[:,ch]*np.exp(-2j*np.pi*c*t),h,'same')[int(.05*FS):int(1.5*FS):240] for ch in(0,1)],1)
        for ch in(0,1):
            z=e[:,ch]; a=abs(z); ph=np.unwrap(np.angle(z)); fi=np.gradient(ph)*FS/240/2/np.pi; W=a**2; mu=(fi*W).sum()/W.sum(); s+=1200/np.log(2)*np.sqrt((W*(fi-mu)**2).sum()/W.sum())/c*W.sum()**.5; w+=W.sum()**.5
    return s/w
if __name__=='__main__':
    np.set_printoptions(precision=0,suppress=True,linewidth=180); hi=(66,69,72,75,78,81,84,87)
    R=[]
    for m in hi: r=ref(m,10,3); F,B=fitB(ref(m,13),m); R.append(pitchwob(r,F,B))
    print('real %.2f'%np.mean(R),['%.1f'%q for q in R])
    base=list(P['g']); raws={}
    def score(name):
        S=[]
        for m in hi: g=params(m,.62); g.update(knobs(m)); g['side']*=.7; y=trim(third(m,.62,3,raw=render(m,g,3))); S.append(pitchwob(y,440*2**((m-69)/12),g['B']))
        print(name,'%.2f'%np.mean(S),['%.1f'%q for q in S],flush=True)
    for g in ([-60]*6,[-6,-9,-3,-4,-3,26],[-12,-12,-6,-6,-4,26],[-3,-7,0,-2,-2,28]):
        P['g']=list(map(float,g)); score('halo '+str(g))
    P['g']=[-12.,-12.,-6.,-6.,-4.,26.]
    for u,d,o,b in((.4,.2,.05,.006),(1.1,.35,.12,.006),(.8,.6,.08,.01)): Q.update(un_hi=u,ds=d,own_hi=o,dB_hi=b); score(str((u,d,o,b)))
