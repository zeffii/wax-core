from map import *
np.set_printoptions(precision=1,suppress=True,linewidth=210)
B2=[500,1000,1500,2000,3000,4000,6000,8000,12000]; S2=[butter(3,(a,b),'band',fs=FS,output='sos') for a,b in zip(B2,B2[1:])]
W=[(.03,.15),(.15,.4),(.4,.8),(.8,1.4),(1.4,2.2),(2.2,3.2)]
CH=((60,63,66,69),(66,69,72,75),(72,75,78,81),(60,66,72,78),(63,69,75,84))
def Q(x): return np.array([[10*np.log10((sosfiltfilt(s,x,axis=0)[int(a*FS):int(b*FS)]**2).sum(1).mean()+1e-13) for a,b in W] for s in S2])
def peaky(x): # contrast: how far the strongest lines stand over the typical level, 2-8k; and flicker of the envelope there
    y=x[int(.4*FS):int(1.4*FS)]; S=(np.abs(np.fft.rfft(y*np.hanning(len(y))[:,None],axis=0))**2).sum(1); f=np.fft.rfftfreq(len(y),1/FS); s=10*np.log10(S[(f>2000)&(f<8000)]+1e-15); e=(sosfiltfilt(butter(3,(2000,8000),'band',fs=FS,output='sos'),x,axis=0)**2).sum(1); k=480; e=10*np.log10(np.add.reduceat(e,np.arange(0,len(e)-k,k))+1e-14)[15:150]; t=np.arange(len(e)); return np.array([np.percentile(s,99.5)-np.percentile(s,50),(e-np.polyval(np.polyfit(t,e,3),t)).std()])
def play(notes,o='',prog='./node'):
    fn='/tmp/ch%d.f32'%os.getpid(); subprocess.run([prog,fn,'48000','3.8',o],input=''.join('0.2 %d %f 99\n'%q for q in notes),text=True,capture_output=True,check=True); x=np.fromfile(fn,'f4').reshape(-1,2).astype(float); return trim(x)
if __name__=='__main__':
    for v,l in ((.45,7),(.7,11)):
        R=[];RP=[]
        for c in CH:
            xs=[trim(ref(m,l,4))[:int(3.4*FS)] for m in c]; n=min(map(len,xs)); xs=[x[:n] for x in xs]; r=sum(xs); R.append(Q(r)-lv(r)); RP.append(peaky(r))
        R=np.array(R); print('\nTOUCH',v,'real tail level',R.mean(0)[:, 2:4].T); print('real contrast/flicker',np.mean(RP,0))
        for o in ('','sum','sympathy=0','air=0','bloom=0','sparkle=0','clip=0','knock=-60','knockroom=0','detune=0'):
            D=[];PK=[]
            for c in CH:
                if o=='sum': xs=[play([(m,v)]) for m in c]; n=min(map(len,xs)); x=sum(q[:n] for q in xs)
                else: x=play([(m,v) for m in c],o)
                D.append(Q(x)-lv(x)); PK.append(peaky(x))
            d=(np.array(D)-R).mean(0); print('%-12s'%(o or 'default'),'contrast/flicker',np.mean(PK,0),'| tail .4-2.2s minus real, bands',B2[:-1],d[:,2:5].mean(1)); 
            if not o: print(d)
