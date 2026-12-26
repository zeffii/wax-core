# From the two simulations to the response wax-core embeds: waves.c up to 4.2 kHz, rays.c above it, the spread of a real (3-D) wave, a
# bounce off the ground, and a loss over the stone tops set so the decay matches the measured one. Writes stonehenge_data.inc and a WAV.
import numpy as np, sys
from scipy.signal import butter,sosfiltfilt,sosfilt,resample_poly
from scipy.io import wavfile
FS=48000; C=343.
dx,dt,t0,sg,n=np.loadtxt('meta.txt'); n=int(n)
rec=np.fromfile('rec.f32','f4').reshape(n,2,5).astype(float)
NF=2**18; f=np.fft.rfftfreq(NF,dt); w=2*np.pi*f
S=np.exp(-.5*(w*sg)**2)*np.exp(-1j*w*t0)*sg*np.sqrt(2*np.pi)/dt
half=np.sqrt(1j*np.maximum(w,1e-9))                       # 2-D line source -> 3-D point source
band=(f<7000)*1.0; hp=1/(1+(35/np.maximum(f,1e-3))**6)**.5
N=int(.88*FS); out=[]
def spec(x): return np.fft.rfft(x,NF)
# non-uniform inverse: evaluate at 48k by zero-padding to a fine grid then interpolating
def to48(X):
    up=8; Z=np.zeros(NF*up//2+1,complex); Z[:len(X)]=X*up; y=np.fft.irfft(Z,NF*up)
    return np.interp(np.arange(N)/FS,np.arange(NF*up)*dt/up,y)
chan=[]
for e in(0,1):
    p,xp,xm,yp,ym=rec[:,e].T
    s=1 if e else -1
    P=spec(p); U=-spec((yp-ym)/(2*dx))*C/(1j*np.maximum(w,30))  # particle velocity across the head line
    X=(.5*P-.5*s*U)/S*half*band*hp            # cardioid facing sideways (hears waves arriving from its side)
    chan.append(to48(X))
wave=np.array(chan)
t=np.arange(N)/FS
direct=2/C
gate=np.clip((t-direct-.0035)/.0015,0,1); gate=np.sin(gate*np.pi/2)**2
spread=1/np.sqrt(np.maximum(t,direct))
full=wave*spread; wave=full*gate
# rays
rng=np.random.default_rng(56)
H=np.fromfile('rays.f64').reshape(-1,16)[:N]
ray=np.zeros((2,N))
for d in range(16):
    a=d*2*np.pi/16; s=np.sin(a)
    x=np.sqrt(H[:,d])*rng.choice([-1,1],N)*np.sqrt(1/np.maximum(t,direct))
    for e,sgn in((0,-1),(1,1)):
        sh=int(round((.09+sgn*-s*.09)/C*FS)); g=.5+.5*sgn*s
        ray[e]+=g*np.roll(x,sh)
xo=4200
lo=butter(4,xo,'low',fs=FS,output='sos'); hi=butter(4,xo,'high',fs=FS,output='sos')
bp=lambda a,b:butter(4,[a,b],'band',fs=FS,output='sos')
m=(t>.02)&(t<.3); E=lambda x,b:(sosfiltfilt(b,x)[:,m]**2).sum()
k=np.sqrt(E(wave,bp(2800,4200))/E(ray,bp(2800,4200)))
x=sosfiltfilt(lo,wave)+k*sosfiltfilt(hi,ray)
def ground(x):                                                # second path bounced off trodden chalk and turf, source and ears 1.5 m up
    te=np.sqrt(np.maximum(t**2-(3.0/C)**2,0)); g=sosfilt(butter(1,2500,'low',fs=FS,output='sos'),x)
    return x+.75*np.array([np.interp(te,t,c) for c in g])
x=ground(x)
blue=.5+.5*np.clip((t-direct-.0255)/.0015,0,1); x=x*blue      # before the trilithons answer, only knee-to-head-high bluestones: about half
# bands: air absorption (dB/m, 12 C, 75% RH) and T30
edges=[0,88,177,354,707,1414,2828,5657,11314,24000]; names=[63,125,250,500,1000,2000,4000,8000,16000]
air=[0,.0004,.001,.002,.004,.009,.028,.1,.3]
def bands(x):
    X=np.fft.rfft(x,2*N); fr=np.fft.rfftfreq(2*N,1/FS); L=np.log2(np.maximum(fr,1)); r=[]; prev=np.zeros_like(fr)
    for i in range(9):
        c=1. if i==8 else np.clip((np.log2(edges[i+1])+.15-L)/.3,0,1); c=np.sin(c*np.pi/2)**2 if i<8 else np.ones_like(fr)
        r.append(np.fft.irfft(X*(c-prev),2*N)[:,:N]); prev=c
    return r
def t30(y,lo_=-5,hi_=-35):
    e=(y**2).sum(0)[::-1].cumsum()[::-1]; d=10*np.log10(e/e[0]+1e-30); a=np.argmax(d<lo_); b=np.argmax(d<hi_)
    if b<=a: return np.nan
    return -60/np.polyfit(t[a:b],d[a:b],1)[0]
B=bands(x); raw=[t30(b) for b in B]
target=[.50,.52,.55,.60,.65,.67,.60,None,None]               # mid (500-2k) averages the measured 0.64 s
y=0; rate=[]
for i,b in enumerate(B):
    if target[i]:                                        # loss over the stone tops: extra decay so T30 lands on target
        l,h=0.,25.
        for _ in range(30):
            q=(l+h)/2; l,h=(q,h) if t30(b*np.exp(-q*t))>target[i] else (l,q)
    else: q=rate[4]+air[i]*C/8.686
    rate.append(q); a=np.exp(-q*t)
    y=y+b*a
from scipy.signal import stft,istft                        # same decay rates, but gliding smoothly over frequency
def shaped(rt):
    fr,ti,Z=stft(x,FS,nperseg=512,noverlap=448); r=np.interp(np.log2(np.maximum(fr,20)),np.log2(names),rt)
    return istft(Z*np.exp(-r[None,:,None]*ti[None,None,:]),FS,nperseg=512,noverlap=448)[1][:,:N]
rt=np.array(rate)
for _ in range(12):                                          # nudge the rates until every band sits on target
    y=shaped(rt); cur=[t30(b) for b in bands(y)]
    for i in range(1,7): rt[i]+=.6*6.908*(1/target[i]-1/cur[i])
    rt=np.maximum(rt,0)
    rt[0]=rt[1]; rt[7]=max(rt[6],rt[7])
rate=list(rt); y=shaped(rt)
B2=bands(y)
F=ground(sosfiltfilt(lo,full)); FB=bands(F); F5=sum(FB[i]*np.exp(-rate[i]*t) for i in(3,4,5))
sp=t<direct+.0025; on=t>=direct-.001
e=(F5**2).sum(0); tot=e.sum(); print('rates',np.round(rate,1)); print('with direct: gain dB',10*np.log10(tot/e[sp].sum()),'D50',e[t<direct+.05].sum()/tot,'EDT',t30(F5,-.1,-10),'T30',t30(F5))
print('band  raw  final'); [print(n_,round(r,2),round(t30(b),2)) for n_,r,b in zip(names,raw,B2)]
off=int(direct*FS); y=y[:,off:]                        # time zero = arrival of the direct (dry) sound
T=y.shape[1]; y[:,-2400:]*=np.cos(np.linspace(0,np.pi/2,2400))**2
y*=.9/abs(y).max()
tt=np.arange(T)/FS; e=(y**2).sum(0)
mid=sum(bands(np.pad(y,((0,0),(0,N-T))))[i] for i in(3,4,5)); print('mid T30',t30(mid),'EDT',t30(mid,-.1,-10)); print('len',T/FS,'LR energy dB',10*np.log10((y[0]**2).sum()/(y[1]**2).sum()),'corr',np.corrcoef(y)[0,1],'k',k)
for ms in range(0,200,10): print(ms,round(10*np.log10(e[(tt>=ms/1e3)&(tt<(ms+10)/1e3)].sum()/e.sum()+1e-12),1),end=' | ')
print('\nspectrum dB',[(n_,round(10*np.log10((b**2).sum()),1)) for n_,b in zip(names,bands(np.pad(y,((0,0),(0,N-T)))))])
i=np.round(np.clip(y.T,-1,1)*8388607).astype('<i4'); b=i.reshape(-1,1).view('u1').reshape(-1,4)[:,:3].tobytes()
import wave as W
with W.open('stonehenge_centre.wav','wb') as o: o.setnchannels(2);o.setsampwidth(3);o.setframerate(FS);o.writeframes(b)
# for wax-core: 0.72 s, nothing above 20.5 kHz (so it can be read at 44.1 kHz without folding), 16 bits
z=sosfiltfilt(butter(8,20500,'low',fs=FS,output='sos'),y)[:,:int(.72*FS)]; z[:,-960:]*=np.cos(np.linspace(0,np.pi/2,960))**2
z=np.round(z*32700/abs(z).max()).astype(int)
def rows(c): return ",\n".join("  "+",".join(map(str,c[i:i+32])) for i in range(0,len(c),32))
with open(sys.argv[1] if len(sys.argv)>1 else 'stonehenge_data.inc','w',newline='\n') as o:
    o.write(f'''// The impulse response of the centre of Stonehenge: 48 kHz, 16 bits, the left ear then the right. Reflections only, timed from the direct sound.
// Our own simulation, no recording. Generated by tools/stonehenge/mk.sh; do not edit by hand.
static constexpr int kStonehengeFrames = {z.shape[1]};
static constexpr std::int16_t kStonehenge[2][kStonehengeFrames] = {{{{
{rows(z[0])}
}}, {{
{rows(z[1])}
}}}};
''')
