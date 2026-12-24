# Packs the tuned piano into src/nodes/piano3_tables.inc: the board's resonances, and for each key its strings, hammer and partials.
from sixth import *
OUT='../../src/nodes/piano3_tables.inc'; lines=[]
def arr(name,a,typ='std::int16_t'):
    a=np.asarray(a).ravel(); s=[]; 
    if typ=='std::int16_t': assert np.abs(a).max()<32768,(name,np.abs(a).max()); s=['%d'%v for v in np.round(a).astype(int)]
    else: s=['%.5gf'%v if ('.' in '%.5g'%v or 'e' in '%.5g'%v) else '%.5g.0f'%v for v in a]
    lines.append('inline constexpr %s %s[%d] = {'%(typ,name,len(a))); row=''
    for t in s:
        if len(row)+len(t)>150: lines.append(row); row=''
        row+=t+','
    lines.append(row+'};')
M=np.load('modes.npz'); f,z,phi,R=M['f'],M['zeta'],M['phi'],M['R']; w=2*np.pi*f
eq=np.interp(np.log2(np.maximum(f,20)),np.log2([20,45,70,500,900,1300,1900,2800,5000,9000,16000]),[-14,-7,0,0,-3,-5.5,-2,0,1.5,3,3]); g=10**(eq/20)/(1+(f/9000)**8)/(1+(25/f)**4)
p=w*(-z+1j*np.sqrt(1-z**2)); res=(p**2*(R*g[:,None]).T/(p-p.conj())); p=p-25.
ZONES=[21,30,40,41,50,59,68,77,88,108]; zp=phi[np.array(ZONES)-21]           # zones x modes
norm=np.abs(res).max(0)*np.abs(zp).max(0); keep=norm>norm.max()*3e-5; print('modes kept',keep.sum(),'of',len(f)); f,p,res,zp=f[keep],p[keep],res[:,keep],zp[:,keep]
rs=np.abs(res).max(0); zs=np.abs(zp).max(0)
arr('kZoneKeys',ZONES); arr('kModeHz',f,'float'); arr('kModeFade',-p.real,'float'); arr('kModeSize',2*rs*zs*10**(-17/20),'float'); arr('kModeMics',np.round(np.stack([res[0].real,res[0].imag,res[1].real,res[1].imag])/rs*32000)); arr('kModeZones',np.round(zp/zs*32000))
def zoneweights(m):
    lo=[i for i,k in enumerate(ZONES) if k<=m and (k<41)==(m<41)][-1]; hi=[i for i,k in enumerate(ZONES) if k>=m and (k<41)==(m<41)][0]; a=0 if hi==lo else (m-ZONES[lo])/(ZONES[hi]-ZONES[lo]); W=np.zeros(len(ZONES)); W[lo]+=1-a; W[hi]+=a; return W
HB=np.load('board3.npz')['H']; first=[0]; Yr=[];Yi=[];G=[]; per={k:[] for k in('b1','b2','b3','B','loss','det','strike','own','dB','Mh','K','p','pos','side','speed','length','mu','ref','loud','ns')}
VS=(.05,.19,.5,.81,1.); lk=[21,27,33,39,45,51,57,63,69,75,81,87,93,99,105,108]; LT=np.zeros((len(lk),4))
for i,m in enumerate(lk):
    for j,v in enumerate((.2,.5,.8,1.)): _,kk=sixth(m,v,.6,parts=True); LT[i,j]=loud(_-kk)
def bridgegain(m,fn): a=np.clip((44-m)/5,0,1); return 10**(a*np.interp(np.log2(np.maximum(fn,20)),np.log2(BASS[:,0]),BASS[:,1])/20)
def eqgain(m,fn): db=at(m,SH['eq']); return 10**(np.interp(np.log2(np.maximum(fn,20)),np.log2(np.r_[20,2**MIDC,12000]),np.r_[db[0],db,db[-1]])/20)
EVEN=json.load(open('keylevel.json')) if os.path.exists('keylevel.json') else dict(offset=[0.]*88,line=None)
OWN=json.load(open('partials.json'))   # every key's own partials (partialfit.py)
VD=(LT-LT.mean(1)[:,None]).mean(0); EVEN['at6']=float(np.interp(.6,[.2,.5,.8,1.],VD))
for m in range(21,109):
    g=params(m,.5); g.update(knobs(m)); f0=440*2**((m-69)/12); B=g['B']; n=np.arange(1,900); fn=n*f0*np.sqrt((1+B*n*n)/(1+B)); fn=fn[fn<17000]; ns=nstr(m)
    i=fn/DF; k=i.astype(int); Y=(ADM[m-21,k]*(1-i+k)+ADM[m-21,k+1]*(i-k))*g['Yk']
    s=2j*np.pi*fn[:,None]; zw=(zoneweights(m)@zp); Hz=[(res[c]*zw/(s-p)+res[c].conj()*zw/(s-p.conj())).sum(1)/1. for c in(0,1)]; Hk=np.abs(HB[m-21][:,np.round(i).astype(int)])**2
    tr=np.sqrt(Hk.sum(0)/np.maximum(sum(abs(h)**2 for h in Hz),1e-20)); 
    if m in(33,60,84): print(m,'trim dB median %.1f spread %.1f'%(20*np.log10(np.median(tr)),20*np.std(np.log10(tr))))
    gain=20*np.log10(np.clip(tr,10**(-.7),10**.7)*eqgain(m,fn)*bridgegain(m,fn))+EVEN['offset'][m-21]; k0=len(Yr); gain=gain+np.array(OWN['gain'][k0:k0+len(gain)]); Yr+=list(Y.real*1e6);Yi+=list(Y.imag*1e6);G+=list(gain*100); first.append(len(Yr))
    dt=np.array({1:[0.],2:[-.5,.5],3:[-.55,.1,.5]}[ns])*g['det']+.1*g['det']*np.random.default_rng(g['seed']).standard_normal(ns)*(ns>1); st=np.array({1:[1.],2:[1.,.93],3:[1.,.95,.9]}[ns])*(1+g['un']*np.array([.5,-.2,-.6])[:ns]); st=st/st.mean()
    for a in('b1','b2','b3','B','own','dB','Mh','p','pos','side'): per[a].append(g[a])
    per['b1'][-1]*=np.sqrt(f0/262)**.5; per['K'].append(g['K']); per['loss']+=list(at(m,SH['loss'])); per['det']+=list(np.pad(dt*g['ds'],(0,3-ns))); per['strike']+=list(np.pad(st,(0,3-ns))); per['ns'].append(ns); per['length'].append(length(m)); per['mu'].append(mu(m)); per['ref'].append(refpeak(m)*10**(EVEN['offset'][m-21]/20))
    per['speed']+=[params(m,v)['v'] for v in VS]; per['loud']+=[(np.interp(m,lk,LT[:,j]) if EVEN['line'] is None else EVEN['line'][m-21]+np.mean(LT[:,j]-LT.mean(1))-EVEN['at6']) for j in range(4)]
arr('kFirstPartial',first,'std::int16_t'); arr('kBridgeRe',np.clip(Yr,-32000,32000)); arr('kBridgeIm',np.clip(Yi,-32000,32000)); arr('kPartialGain',np.clip(G,-32000,32000)); arr('kTouch',json.load(open('touch.json')),'float'); SD=json.load(open('sides.json')); arr('kSideGain',np.array(SD['gain'])*100); arr('kSideLoss',np.array(SD['loss'])*100); arr('kHeldBack',json.load(open('held.json')),'float'); arr('kPartialLoss',np.array(OWN['loss'])*100)
for a,n in dict(ns='kStrings',b1='kLoss1',b2='kLoss2',b3='kLoss3',B='kInharmonicity',own='kOwnCents',dB='kOwnStiffness',Mh='kHammerMass',K='kFeltStiffness',p='kFeltPower',pos='kStrikePlace',side='kSideways',length='kLength',mu='kWeight',ref='kClipPeak',loss='kBandLoss',det='kDetune',strike='kStringShare',speed='kHammerSpeed',loud='kLoudness').items(): arr(n,per[a],'float' if a!='ns' else 'std::int16_t')
cl=np.concatenate([cluster(1.,SH['length'],11),cluster(1.,SH['short'],3)],1).T; c0=np.abs(cl).max(); arr('kBloomNoise',np.round(cl/c0*32000)); lines.append('inline constexpr double kBloomScale = %.6g;'%(c0/32000)); lines.append('inline constexpr int kBloomLength = %d;   // samples at 48 kHz'%cl.shape[1])
K6=json.load(open('knock6.json')); arr('kKnockLevel',K6['lev'],'float'); arr('kKnockLength',K6['tau'],'float'); arr('kAirLevel',P['g'],'float'); arr('kAirTime',P['t'],'float')
open(OUT,'w').write('// Made by tools/piano3/export.py; not edited by hand. The numbers were tuned against the Salamander Grand Piano recordings\n// by Alexander Holm (CC-BY 3.0); no recording is in here.\n'+'\n'.join(lines)+'\n'); print('partials',len(Yr),'size KB',os.path.getsize(OUT)//1024)
