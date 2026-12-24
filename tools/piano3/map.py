# How far the node is from the recorded piano: third-octave-ish bands by time, for keys 21..87 and four touches.
import warnings; warnings.filterwarnings('ignore')
from nodechk import *
import sys
from scipy.signal import butter,sosfiltfilt
from concurrent.futures import ProcessPoolExecutor as PP
ED=[60,125,250,500,1000,2000,4000,8000,14000]
TM=[0,.012,.03,.06,.12,.25,.5,1,1.8,2.8]
SO=[butter(3,(a,b),'band',fs=FS,output='sos') for a,b in zip(ED,ED[1:])]
LV=((.3,5),(.45,7),(.6,10),(.8,13)); KS=list(range(21,88,3))
def lv(x): return 10*np.log10((x[int(.03*FS):int(.5*FS)]**2).sum(1).mean()+1e-13)
def P(x): 
    x=np.vstack([np.zeros((2400,2)),x]); o=[]
    for s in SO: y=(sosfiltfilt(s,x,axis=0)**2).sum(1)[2400:]; o.append([10*np.log10(y[int(a*FS):int(b*FS)].mean()+1e-13) for a,b in zip(TM,TM[1:])])
    return np.array(o)
def render(m,v,o='',node_='./node'):
    fn='/tmp/mp%d_%d.f32'%(m,os.getpid()); subprocess.run([node_,fn,'48000','3.2',o],input='0.2 %d %f 99\n'%(m,v),text=True,capture_output=True,check=True); x=np.fromfile(fn,'f4').reshape(-1,2).astype(float); os.remove(fn); return trim(x)
def one(a):
    m,o,prog=a; return [P(y)-lv(y) for y in (render(m,v,o,prog) for v,_ in LV)]
def realone(m):
    r=[]
    for v,l in LV:
        x=trim(ref(m,l,8)); x=x[:int(8*FS)]; q=P(x)-lv(x); fl=[10*np.log10((sosfiltfilt(s,x[-int(.6*FS):],axis=0)**2).sum(1).mean()+1e-13)-lv(x) for s in SO]; q[(q<np.array(fl)[:,None]+5)|(q<-62)]=np.nan; r.append(q)
    return r
def real():
    if not os.path.exists('/tmp/map_real.npy'):
        with PP(2) as p: np.save('/tmp/map_real.npy',np.array(list(p.map(realone,KS))))
    R=np.load('/tmp/map_real.npy')
    for i,m in enumerate(KS):
        f0=440*2**((m-69)/12)
        for b in range(len(SO)):
            if ED[b+1]<.8*f0: R[i,:,b,4:]=np.nan   # below the note there is only the room's rumble
    return R
def node(o='',prog='./node'):
    with PP(2) as p: return np.array(list(p.map(one,[(m,o,prog) for m in KS])))
def score(D): # rms dB: transient (first 60 ms), body (60-500 ms), tail
    f=lambda d:np.sqrt(np.nanmean(d**2)); return 'all %.2f  transient %.2f body %.2f tail %.2f'%(f(D),f(D[...,:3]),f(D[...,3:6]),f(D[...,6:]))
if __name__=='__main__':
    np.set_printoptions(precision=0,suppress=True,linewidth=200)
    R=real(); D=node(*sys.argv[1:])-R; np.save('/tmp/map_d.npy',D); print(score(D))
    G=((0,5),(5,10),(10,15),(15,20),(20,23))
    for a,b in G:
        print('keys',KS[a],KS[b-1],score(D[a:b])); print(np.nanmean(D[a:b],(0,1))); print(' touch: loud minus soft error by band, transient/body',np.nanmean(D[a:b,3]-D[a:b,0],0)[:,:3].mean(1).round(),np.nanmean(D[a:b,3]-D[a:b,0],0)[:,3:6].mean(1).round())
    # how consistent: spread left when each group's mean error is taken away
    print('left after removing per-key mean over touches: ',score(D-np.nanmean(D,1,keepdims=True)),'| after removing group means',score(np.concatenate([D[a:b]-np.nanmean(D[a:b],(0,1)) for a,b in G])))
