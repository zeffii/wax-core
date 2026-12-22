from sixth import *
import subprocess,sys
def node(notes,secs,opts='',fs=48000,quiet=True):
    r=subprocess.run(['./node','/tmp/nn.f32',str(fs),str(secs),opts],input=''.join('%f %d %f %f\n'%q for q in notes),capture_output=True,text=True); assert r.returncode==0,r.stderr
    if not quiet: print(r.stderr.strip())
    return np.fromfile('/tmp/nn.f32','f4').reshape(-1,2).astype(float)
MATCH='knock=0,bloom=0,knockroom=0'
if __name__=='__main__':
    np.set_printoptions(precision=1,suppress=True,linewidth=170)
    for n,ks in(('low',(27,33,39)),('mid',(48,54,60)),('high',(66,72,78))):
        A=[];B=[];L=[];W=[];C=[]
        for m in ks:
            for v,l in((.5,8),(.75,12)):
                r=trim(ref(m,l,3)); p=trim(sixth(m,v,3)); q=trim(node([(.3,m,v,99)],3.6,MATCH)); L.append((10*np.log10((q[:96000]**2).sum()/(p[:96000]**2).sum()))); e=[env(y) for y in(r,p,q)]; e=[y-y.max() for y in e]; ok=e[0]>-50; A.append(np.where(ok,e[1]-e[0],np.nan)); B.append(np.where(ok,e[2]-e[0],np.nan)); C.append(np.corrcoef(q[:96000].T)[0,1])
            W.append(pitchwob(q,440*2**((m-69)/12),params(m,.6)['B']))
        with np.errstate(all='ignore'): print(n,'level node-prototype dB',np.array(L),'\n  shape error by band: prototype',np.nanmean(abs(np.nanmean(A,0)),1),'node',np.nanmean(abs(np.nanmean(B,0)),1),'wobble',np.array(W),'corr',np.array(C)[::2])
