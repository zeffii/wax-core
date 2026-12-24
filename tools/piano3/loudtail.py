from chord import *
import sys
BF=[500,1000,2000,3000,4000,6000,8000,12000]; SF=[butter(3,(a,b),'band',fs=FS,output='sos') for a,b in zip(BF,BF[1:])]
def T(x): return np.array([[10*np.log10((sosfiltfilt(s,x,axis=0)[int(a*FS):int(b*FS)]**2).sum(1).mean()+1e-13) for a,b in ((.03,.15),(.15,.4),(.4,1),(1,2),(2,3))] for s in SF])
def flick(x):
    o=[]
    for s in SF[1:6]:
        e=(sosfiltfilt(s,x,axis=0)**2).sum(1); k=480; e=10*np.log10(np.add.reduceat(e,np.arange(0,len(e)-k,k))+1e-14)[15:150]; t=np.arange(len(e)); o.append((e-np.polyval(np.polyfit(t,e,3),t)).std())
    return np.array(o)
if __name__=='__main__':
    KK=list(range(54,88,3))
    for v,l in ((.45,7),(.7,11),(.85,14),(1.,16)):
        r=[trim(ref(m,l,4)) for m in KK]; n=[play([(m,v)],*sys.argv[1:]) for m in KK]
        hiss=[10*np.log10((sosfiltfilt(s,ref(m,l,8)[-int(.6*FS):],axis=0)**2).sum(1).mean()+1e-13) for m in KK[:1] for s in SF]
        R=np.array([T(x)-lv(x) for x in r]); N=np.array([T(x)-lv(x) for x in n]); print('v',v,'single notes, node minus real; bands',BF[:-1]); print(np.nanmean(N-R,0).T); print(' 4-6k at 0.4-1 s by key',(N-R)[:,4,2]); print(' 3-4k',(N-R)[:,3,2]); print(' beating depth real',np.mean([flick(x) for x in r],0),'node',np.mean([flick(x) for x in n],0))
