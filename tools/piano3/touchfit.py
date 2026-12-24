# Each key's touch: how much a harder blow stiffens its felt, so loud notes open up as the recorded ones do (touch.json).
from map import *
import re,json
T='../../src/nodes/piano3_tables.inc'
def put(a): s=open(T).read(); s=re.sub(r' kTouch\[88\] = \{.*?\};',lambda m:' kTouch[88] = {\n'+','.join('%.3ff'%v for v in a)+',};',s,flags=re.S); open(T,'w').write(s); subprocess.run(['bash','mk.sh'],check=True)
def keys(k): return np.interp(np.arange(21,109),KS,k)
V=np.array([v for v,_ in LV]); V=V-V.mean()
def slope(D): # dB per unit of velocity, bands 1-2k 2-4k (4-8k), first half second
    s=np.nansum(D*V[None,:,None,None],1)/(V**2).sum(); s[np.isnan(D).any(1)]=np.nan; return np.nanmean(s[:,4:7,1:6]*np.array([.6,1.2,1.])[None,:,None],(1,2))
if __name__=='__main__':
    R=real(); W0=(1,1,1); a=np.zeros(len(KS)); D0=node()-R; e=slope(D0); print('before',score(D0),'\n slope error',e.round()); put(keys(a+4)); e1=slope(node()-R); g=np.nanmean((e1-e))/4; print('one unit does',(e1-e).round(1)/4,g)
    for it in range(4):
        e=np.where(np.isnan(e),0,e); sm=np.convolve(np.pad(e,1,'edge'),[.25,.5,.25],'valid'); a=np.clip(a-.8*sm/g,-3,12); put(keys(a)); D=node()-R; e=slope(D); print(it,score(D),'\n',a.round(1),'\n slope error',e.round(),flush=True)
    json.dump(keys(a).tolist(),open('touch.json','w'))
