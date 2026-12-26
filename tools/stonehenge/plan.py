# Stone plan, c. 2200 BC. x = along the axis towards the NE opening, y = across; metres; listener at 0,0.
import numpy as np
rng=np.random.default_rng(2200)
def stone(x,y,facing,w,d,rough):
    # rounded, slightly lumpy block: w along the face, d deep; facing = angle of its normal
    n=48; t=np.linspace(0,2*np.pi,n,endpoint=False); e=0.32
    u=np.sign(np.cos(t))*abs(np.cos(t))**e*w/2; v=np.sign(np.sin(t))*abs(np.sin(t))**e*d/2
    b=sum(rng.normal()*np.cos(k*t+rng.uniform(0,6.28))/k**.5 for k in range(2,11))*rough
    r=1+b/np.hypot(u,v); u,v=u*r,v*r
    c,s=np.cos(facing),np.sin(facing)
    return np.c_[x-s*u+c*v, y+c*u+s*v]
S=[]
J=lambda s: rng.normal()*s
for i in range(30):                                   # sarsen circle, 30 uprights
    a=(i+.5)*2*np.pi/30; r=14.8+.55+J(.06)
    S.append(stone(r*np.cos(a),r*np.sin(a),a+J(.03),2.1+J(.1),1.1+J(.08),.03))
for x,y,f in [(-7.4,0,np.pi),(-2.6,7.0,np.pi/2+.42),(-2.6,-7.0,-np.pi/2-.42),(3.0,7.5,np.pi/2-.12),(3.0,-7.5,-np.pi/2+.12)]:
    for s in(-1,1):                                   # five trilithons, narrow slot between the uprights
        o=s*(1.05+.2); S.append(stone(x-np.sin(f)*o,y+np.cos(f)*o,f+J(.03),2.05+J(.08),1.2+J(.06),.035))
for i in range(60):                                   # bluestone circle (low stones: narrowed, part of the wave passes over)
    a=(i+.5)*2*np.pi/60+J(.012); r=11.6+J(.15)
    S.append(stone(r*np.cos(a),r*np.sin(a),a+J(.2),.6+J(.08),.5+J(.06),.03))
for i in range(19):                                   # inner bluestones, open to the NE
    a=np.radians(48+i*(264/18)); S.append(stone(5.3*np.cos(a)*1.0,5.6*np.sin(a),a+J(.12),.5+J(.05),.42+J(.04),.02))
SRC=(-2.0,0.0)                                        # the sound, two metres in front of you
if __name__=='__main__':
    with open('plan.txt','w') as f:
        f.write(f"{len(S)}\n")
        for p in S:
            f.write(f"{len(p)}\n"+"\n".join(f"{a:.5f} {b:.5f}" for a,b in p)+"\n")
    import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
    plt.figure(figsize=(6,6)); [plt.fill(p[:,0],p[:,1],'k') for p in S]; plt.plot(0,0,'ro'); plt.plot(*SRC,'bx'); plt.axis('equal'); plt.savefig('plan.png',dpi=80)
