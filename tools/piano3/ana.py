import numpy as np, subprocess
FS=48000; NAMES=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B']
def ref(m,layer,secs=8):
    n='%s%dv%d'%(NAMES[m%12],m//12-1,layer); r=subprocess.run(['ffmpeg','-v','error','-i','recordings/Samples/%s.flac'%n,'-t',str(secs+1),'-f','f32le','-ac','2','-'],capture_output=True).stdout
    x=np.frombuffer(r,'f4').reshape(-1,2).astype(float); e=np.abs(x).max(1); i=np.argmax(e>.05*e.max()); return x[max(0,i-96):][:int(secs*FS)]
def fitB(x,m):   # inharmonicity and true pitch from the peaks
    y=x[int(.08*FS):int(.08*FS)+(1<<16)].sum(1); y=y*np.hanning(len(y)); S=np.abs(np.fft.rfft(y,1<<18)); df=FS/(1<<18); f0=440*2**((m-69)/12); B=B0=float(np.exp(np.interp(m,[21,33,51,60,69,84,96,108],np.log([1.5e-4,8.8e-5,1.26e-4,2.9e-4,6.4e-4,2.0e-3,6e-3,1.5e-2])))); F=f0
    ns=[];fs=[]
    for n in range(1,50):
        c=n*F*np.sqrt(1+B*n*n); w=.03*F+c*.0015*(1+n*.02); 
        if c>(9000 if m<78 else 15000): break
        a,b=int((c-w)/df),int((c+w)/df); k=a+np.argmax(S[a:b]); 
        if S[k]<(8 if m<78 else 20)*np.median(S[max(0,a-2000):b+2000]): continue
        ns.append(n);fs.append(k*df)
        if len(ns)>=4:
            N=np.array(ns,float);Q=np.array(fs)/N; A=np.stack([np.ones(len(N)),N**2],1); W=N; s=np.linalg.lstsq(A*W[:,None],Q**2*W,rcond=None)[0]; F=np.sqrt(s[0]);B=float(np.clip(s[1]/s[0],B0*.5,B0*2))
    return F,B
def partials(x,F,B,count=40,times=(.05,.15,.4,.9,1.8,3.5)):
    # level in dB of each partial at a few moments, both microphones summed in power
    out=[]; t=np.arange(len(x))/FS
    for n in range(1,count+1):
        c=n*F*np.sqrt(1+B*n*n)
        if c>12000: break
        win=max(.06,min(.2,4/F)); L=int(win*FS); w=np.hanning(L); w/=w.sum(); row=[]
        for T in times:
            a=max(0,int((T)*FS)-L//2); s=x[a:a+L]
            if len(s)<L: row.append(-150);continue
            e=np.exp(-2j*np.pi*c*np.arange(L)/FS)*w; row.append(10*np.log10(sum(abs((s[:,ch]*e).sum())**2 for ch in(0,1))+1e-16))
        out.append(row)
    return np.array(out)
