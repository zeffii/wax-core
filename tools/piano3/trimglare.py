# Last touch on the glare: where a key's highs (over 3.5 kHz) still stand over the recording's on harder blows, take them down. Never up.
from heldfit import *
from partialfit import tab,SB
import warnings; warnings.filterwarnings('ignore')
K2=list(range(48,100,3)); keys=np.arange(21,109)
with PP(2) as p: R=np.array(list(p.map(r1,K2)))
P0=json.load(open('partials.json')); first=tab('kFirstPartial',open(T).read()).astype(int); G=np.array(P0['gain']); H=np.array(json.load(open('held.json')))
for it in range(3):
    with PP(2) as p: D=np.array(list(p.map(n1,K2)))-R
    st=np.nanmean(D[:,:3],(1,3)); hot=np.nanmean(D[:,2:],(1,3))-np.nanmean(D[:,:2],(1,3)); st=np.nan_to_num(st); hot=np.nan_to_num(hot)
    print(it,'mean error 4-6k',st[:,0].round(),'\n   6-9k',st[:,1].round(),'\n   gain with force beyond the real',hot.mean(1).round(),flush=True)
    if it==2: break
    cut=np.clip(.7*st,0,10); a=np.interp(keys,K2,cut[:,0])*(keys>=48); b=np.interp(keys,K2,cut[:,1])*(keys>=48)
    for m in keys:
        i,j=first[m-21],first[m-20]; k=np.arange(1,j-i+1); B=SB[m-21]; hz=k*440*2**((m-69)/12)*np.sqrt((1+B*k*k)/(1+B)); G[i:j]-=np.interp(np.log2(hz),np.log2([3300,4400,5600,7000]),[0,a[m-21],a[m-21],b[m-21]])
    H=np.clip(H+np.interp(keys,K2,np.clip(hot.mean(1)/.3/.9*.6,0,40))*(keys>=48),0,90)
    P0['gain']=G.round(2).tolist(); json.dump(P0,open('partials.json','w')); json.dump(H.tolist(),open('held.json','w')); subprocess.run('python3 export.py | tail -1; bash mk.sh; python3 level.py; python3 export.py | tail -1; bash mk.sh',shell=True,check=True)
