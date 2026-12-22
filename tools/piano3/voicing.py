# what the plate model leaves out (lid, strings and frame over the board, microphones): one gentle curve for the whole instrument
import numpy as np
d=dict(np.load('board.npz')); f=np.fft.rfftfreq(1<<15,1/48000); 
db=np.interp(np.log2(np.maximum(f,20)),np.log2([20,45,70,500,900,1300,1900,2800,5000,9000,16000]),[-14,-7,0,0,-3,-5.5,-2,0,1.5,3,3])
H=d['H']*10**(db/20); ir=np.fft.irfft(H,1<<15)[:,:,:24000]; ir*=np.r_[np.ones(18000),np.hanning(12000)[6000:]]
d['H']=H.astype('c8'); d['ir']=ir.astype('f4'); np.savez('board2.npz',**d)
