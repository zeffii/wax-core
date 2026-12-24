# The bright part of the knock, 2 kHz and up, at four places on the keyboard: what the recordings have in the first moment beyond the node's strings (knock6.json).
from map import *
import re,json
T='../../src/nodes/piano3_tables.inc'; AK=(39,57,75,87); BM={3:5,4:6,5:7}
def put(K):
    s=open(T).read()
    for n,a in(('kKnockLevel',K['lev']),('kKnockLength',K['tau'])): s=re.sub(r' %s\[\d+\] = \{.*?\};'%n,lambda m:' %s[24] = {\n'%n+','.join('%.5ff'%v for r in a for v in r)+',};',s,flags=re.S)
    open(T,'w').write(s); subprocess.run(['bash','mk.sh'],check=True)
if __name__=='__main__':
    K=json.load(open('knock6.json')); R=real(); put(K); S=node('knock=-60'); p=lambda d:10**(d/10)
    print('strings only',score(S-R))
    for it in range(6):
        N=node(); D=N-R; print(it,score(D),'| first 30 ms, 2k 4k 8k by place',[np.nanmean(D[[i for i,k in enumerate(KS) if abs(k-a)<=(9 if a<75 else 6)]][:,:,5:8,:2],(0,1,3)).round(1).tolist() for a in AK],flush=True)
        if it==5: break
        for j,a in enumerate(AK):
            g=[i for i,k in enumerate(KS) if abs(k-a)<=(9 if a<75 else 6)]
            for b,mb in BM.items():
                with np.errstate(all='ignore'):
                    want=np.nanmean(p(R[g][:,:,mb])-p(S[g][:,:,mb]),1) if 0 else p(R[g][:,:,mb])-p(S[g][:,:,mb]); have=p(N[g][:,:,mb])-p(S[g][:,:,mb]); w=np.nanmedian(want/p(R[g][:,:,mb]),(0,1)); h=np.nanmedian(have/p(R[g][:,:,mb]),(0,1))
                e=10*np.log10(max(np.nanmean(w[:2]),.02)/max(np.nanmean(h[:2]),.002)); K['lev'][j][b]=float(np.clip(K['lev'][j][b]+.7*np.clip(e,-8,8),-90,0))
                if not np.isnan(w[2]) and w[2]>.02 and h[2]>.002 and np.nanmean(w[:2])>.05: t=10*np.log10(w[2]/np.nanmean(w[:2])*np.nanmean(h[:2])/h[2]); K['tau'][j][b]=float(np.clip(K['tau'][j][b]*np.exp(.08*np.clip(t,-6,6)),.002,.03))
        put(K); json.dump(K,open('knock6.json','w'))
    print(np.array(K['lev']).round(1),'\n',(np.array(K['tau'])*1000).round(1))
