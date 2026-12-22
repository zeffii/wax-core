# A note as two events: the action (knock) and the resonance. Splits recordings into the two, and builds the model the same way.
from shape import *
from scipy.ndimage import median_filter
from scipy.signal import stft, istft
def split(x,n=2048):   # what is steady in time is tone, what is broad in pitch and brief is knock
    x=np.pad(x[:int(1.2*FS)],((2048,0),(0,0))); f,t,Z=stft(x.T,FS,nperseg=n,noverlap=n-128,window='hann'); A=np.sqrt((abs(Z)**2).sum(0)); H=median_filter(A,(1,75)); Pq=median_filter(A,(23,1)); mk=Pq**2/(Pq**2+H**2+1e-20); _,k=istft(Z*mk,FS,nperseg=n,noverlap=n-128); return k.T[2048:2048+int(.5*FS)]
BK=((60,250),(250,700),(700,1800),(1800,4500),(4500,12000)); TK=(.005,.015,.03,.05,.08,.13)
def kenv(k,win=.008):
    o=[]
    for a,b in BK:
        y=sosfiltfilt(butter(4,(a/(FS/2),b/(FS/2)),'band',output='sos'),k,axis=0); W=np.hanning(int(max(win,1/a)*FS)); p=np.convolve((y**2).sum(1),W/W.sum(),'same'); o.append([10*np.log10(p[int(t*FS)]+1e-13) for t in TK])
    return np.array(o)
def loud(x): return 10*np.log10((x[int(.03*FS):int(.4*FS)]**2).sum(1).mean()+1e-13)
if __name__=='__main__':
    np.set_printoptions(precision=0,suppress=True,linewidth=170); print('knock under the note (dB), bands 60-250-700-1.8k-4.5k-12k; times ms',[int(t*1000) for t in TK],' real | model minus real')
    for n,ks in(('low',(33,39,45)),('mid',(51,57,63)),('high',(69,75,81))):
        for v,l in((.3,5),(.75,12)):
            A=[];B_=[]
            for m in ks: r=trim(ref(m,l,2)); y=trim(fifth(m,v,2)); A.append(kenv(split(r))-loud(r)); B_.append(kenv(split(y))-loud(y))
            a=np.mean(A,0);b=np.mean(B_,0); print(n,'vel',v); print(np.hstack([a,np.full((5,1),np.nan),b-a]))
