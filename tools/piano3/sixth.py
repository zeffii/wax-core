from two import *
KA=[39,57,75]; KN=dict(lev=[[-14,-14,-18,-28,-50],[-13,-10,-17,-27,-50],[-18,-10,-10,-22,-38]],tau=[[.030,.030,.022,.014,.009],[.030,.016,.010,.010,.008],[.035,.016,.010,.009,.008]],vel=[0,0,2.,6.,9.],amount=0.)
def knock(m,vel,n,tone):   # wood, felt and frame: a burst in five bands, each with its own length, at a level tied to how loud the note is
    rng=np.random.default_rng(int(m)*31+int(vel*97)); L=min(n,int(.3*FS)); t=np.arange(L)/FS; out=np.zeros((L,2))
    for b,(a,c) in enumerate(BK):
        lev=np.interp(m,KA,[KN['lev'][i][b] for i in range(3)])+KN['vel'][b]*(vel-.52)/.45; tau=np.interp(m,KA,[KN['tau'][i][b] for i in range(3)])
        mid=rng.standard_normal(L+400); sd=rng.standard_normal(L+400); z=sosfilt(butter(5,(a/(FS/2),c/(FS/2)),'band',output='sos'),np.stack([mid+.45*sd,mid-.45*sd]),axis=1)[:,400:]
        z/=np.sqrt((z**2).mean()); rise=.0008+.0012*(b==0); out+=(z*(1-np.exp(-t/rise))*np.exp(-t/tau)).T*10**((tone+lev)/20)/np.sqrt(2)
    return np.pad(out,((0,n-L),(0,0)))*10**(KN['amount']/20)
def sixth(m,vel,secs,off=None,parts=False):
    g=params(m,vel); g.update(knobs(m)); g['loss']=list(at(m,SH['loss'])); f,h=render(m,g,secs); f=damp(f,off); f=fftconvolve(f,eqh(at(m,SH['eq'])))[:len(f)]; c,sp=clipped(m,f)
    y=(bridge(m,mic(m,c+P['ph']*phantom(m,f)))+mic(m,sp))*10**(-17/20)
    u=float(np.interp(m,[48,57],[0,np.pi/2])); C_=np.cos(u)*cluster(SH['bloom'],SH['length'],11)+np.sin(u)*cluster(SH['bloom'],SH['short'],3); M=y.sum(1)/2; Sd=(y[:,0]-y[:,1])/2; n=len(M); T_=np.arange(n)/FS
    co=fftconvolve(M,C_[:,0])[:n]*float(np.interp(m,[40,54,66],[1,.75,SH['hib']])); w1=fftconvolve(M,C_[:,1])[:n]; w2=fftconvolve(Sd,C_[:,2])[:n]
    M2=M*.8+co; S2=Sd*.8+w2+.6*w1*np.exp(-T_/.15); lo=sosfilt(butter(1,260/(FS/2),output='sos'),S2); S2=S2+np.clip((48-m)/12,0,1)*.7*w1*np.exp(-T_/.12)
    S2=(S2-SH['narrow']*(1-np.exp(-T_/.25))*lo*np.clip((60-m)/18,0,1))*float(np.interp(m,[58,72],[1,.62])); ring=np.stack([M2+S2,M2-S2],1)
    if KN.get('apart',0): ring=ring*(1-KN['apart']*np.exp(-(T_/float(np.interp(m,[36,72],[.030,.016])))**2))[:,None]   # the resonance opens behind the knock
    k=knock(m,vel,n,loud(ring[:int(.5*FS)]) if n>=.5*FS else loud(np.pad(ring,((0,int(.5*FS)),(0,0)))))
    out=air(ring,tail(P['g'],P['t']))+k+.35*(air(k,tail(P['g'],P['t']))-k); return (out,k) if parts else out
if __name__=='__main__':
    np.set_printoptions(precision=0,suppress=True,linewidth=170); G=((33,39,45),(51,57,63),(69,75,81)); TG={}
    for ks in G:
        for m in ks:
            for v,l in((.3,5),(.75,12)): r=trim(ref(m,l,2)); TG[m,v]=kenv(split(r))-loud(r)
    for it in range(7):
        O=[]
        for i,ks in enumerate(G):
            D={v:np.mean([kenv(split(y))-loud(y)-TG[m,v] for m in ks for y in [trim(sixth(m,v,1.5))]],0) for v in(.3,.75)}; d=(D[.3]+D[.75])/2; O.append(d)
            for b in range(5):
                if it<6:
                    KN['lev'][i][b]=float(np.clip(KN['lev'][i][b]-.8*d[b,:2].mean(),-75,2)); KN['tau'][i][b]=float(np.clip(KN['tau'][i][b]*np.exp(-.05*(d[b,2:4].mean()-d[b,:2].mean())),.004,.05))
        print(it,'first 15 ms %.1f dB, 30-50 ms %.1f'%(np.mean([abs(d[:,:2]).mean() for d in O]),np.mean([abs(d[:,2:4]).mean() for d in O])),flush=True)
    for d in O: print(d)
    json.dump(KN,open('knock.json','w')); print({k:np.round(KN[k],3).tolist() for k in('lev','tau')})
elif os.path.exists('knock.json'): KN.update(json.load(open('knock.json')))
