import numpy as np, sys
a=float(sys.argv[1]); d=dict(np.load('board2.npz')); N=1<<15; t=np.arange(N)/48000.; w=np.exp(-a*t); w[N*3//4:]=0
def f(X): return np.fft.rfft(np.fft.irfft(X,N)*w,N).astype('c8')
A=f(d['adm']); A.real=np.maximum(A.real,3e-5); d['adm']=A; H=f(d['H']); d['H']=H; ir=np.fft.irfft(H,N)[:,:,:24000]; d['ir']=ir.astype('f4'); np.savez('board3.npz',**d)
