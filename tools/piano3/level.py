# Evens out the keys: each is brought to a smooth line across the keyboard, keeping a little of its own character.
from nodechk import *
ks=np.arange(21,109); KEEP=.2; p='keylevel.json'; now=json.load(open(p)) if os.path.exists(p) else None
q=np.array([loud(node([(0.,int(m),.6,99)],.6,'knock=-60,bloom=0,knockroom=0,keyup=-60,sympathy=0')) for m in ks])
if now is None:
    fit=np.poly1d(np.polyfit(ks,np.clip(q,np.poly1d(np.polyfit(ks,q,3))(ks)-6,None),4))(ks); now=dict(offset=[0.]*88,line=(fit).tolist(),target=(fit+np.clip(KEEP*(q-fit),-1.5,1.5)).tolist())
dev=q-np.array(now['line']); print('spread from the line: rms %.1f worst %.1f, neighbours differ by at most %.1f dB'%(dev.std(),abs(dev).max(),abs(np.diff(q)).max()))
now['offset']=(np.array(now['offset'])+np.array(now['target'])-q).tolist(); json.dump(now,open(p,'w'))
