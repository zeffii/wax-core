// Fits the shape of every overtone's fade (two directions of swing: how fast each fades, and how strong the sideways one is) to what was
// measured, straight from the oscillators. stdin: "key n t0 t1 .. t7 r0 h0 .. r3 h3" (windows' edges; level dB; 1 if only a ceiling); stdout: "key n loss side sideloss level m0..m3 before0..3".
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>
#define private public
#include "nodes/piano3_strings.h"
#undef private
#include <cstdio>
using namespace wax; using namespace wax::piano3; using C=std::complex<double>;
struct Partial { KeyStrings& k; int n; double own; double t[8];
  void levels(double loss,double side,double sideLoss,double* out){
    StringSettings st; const int S=(int)k.of(kStrings); const double f0=440*std::exp2((k.key_-69)/12.0),L=k.of(kLength),W=k.of(kWeight),Z=W*2*L*f0,B=k.of(kInharmonicity),hz=f0*n*std::sqrt((1+B*n*n)/(1+B));
    std::array<double,3> share{}; double sum=0; for(int s=0;s<S;s++){share[s]=k.of(kStringShare,s,3);sum+=share[s];} for(double&s:share)s*=S/sum;
    const size_t at=kFirstPartial[k.index()]+n-1; const C give(kBridgeRe[at]*1e-6,kBridgeIm[at]*1e-6); const double taken=2*f0*Z;
    std::array<C,3> own_{}; std::array<double,3> turn{}; for(int s=0;s<S;s++){ const double cents=k.of(kDetune,s,3)+k.of(kOwnCents)*k.flaw(n,s)+865*k.of(kOwnStiffness)*B*n*n*k.flaw(0,s); turn[s]=kTwoPi*hz*std::exp2(cents/1200); own_[s]=C(-loss,turn[s]); }
    static std::vector<KeyStrings::Oscillator> m; m.clear(); KeyStrings::addCoupled(m,own_,share,S,-taken*give,1,1./S,1);
    for(int s=0;s<S;s++){ KeyStrings::Oscillator o; o.rate=C(-sideLoss-taken*.06*std::abs(give),turn[s]*std::exp2(.4/1200)); o.push=share[s]/S*k.of(kSideways); o.out=-k.of(kSideways)*std::pow(10.,side/20); m.push_back(o);}
    for(auto&o:m){o.rate-=C(0,kTwoPi*hz);}
    for(int w=0;w<5;w++){ const int N=w<4?48:24; double e=0,q=0; for(int i=0;i<N;i++){ const double u=(i+.5)/N,h=std::sin(kPi*u),T=w<4?t[2*w]+(t[2*w+1]-t[2*w])*u:.003+.045*u; C x=0; for(auto&o:m)x+=o.push*o.out*std::exp(o.rate*T); e+=std::norm(x)*h*h*h*h; q+=h*h*h*h; } out[w]=10*std::log10(e/q+1e-30);} }
};
int main(){ std::vector<KeyStrings::Oscillator> scratch; std::vector<std::unique_ptr<KeyStrings>> K; for(int i=0;i<88;i++){K.push_back(std::make_unique<KeyStrings>(21+i,48000,scratch));K.back()->settings_={};}
  int key,n; while(std::scanf("%d %d",&key,&n)==2){ Partial p{*K[key-21],n,0,{}}; double r[4]; int h[4]; for(double&x:p.t)if(std::scanf("%lf",&x)!=1)return 1; for(int w=0;w<4;w++)if(std::scanf("%lf %d",&r[w],&h[w])!=2)return 1; double onset; if(std::scanf("%lf",&onset)!=1)return 1;
    KeyStrings&k=p.k; const double f0=440*std::exp2((key-69)/12.0),B=k.of(kInharmonicity),hz=f0*n*std::sqrt((1+B*n*n)/(1+B)); p.own=k.lossAt(hz); const size_t at=kFirstPartial[k.index()]+n-1;
    const double L0=std::max(.2*p.own,p.own+kPartialLoss[at]*.01),S0=kSideGain[at]*.01,Q0=std::max(.2*p.own,L0+kSideLoss[at]*.01);
    double old[5]; p.levels(L0,S0,Q0,old); if(onset>900)onset=old[4]-old[0];
    const double lo[3]={std::log(.2*p.own),-24,std::log(.2*p.own)},hi[3]={std::log(std::max(p.own*8,40.)),24,std::log(std::max(p.own*4,12.))},pull[3]={2.5,12,1.2}; // (how far each may stray before it costs a dB)
    const double home[3]={std::log(L0),0,std::log(std::max(.2*p.own,std::min(L0,p.own)))};
    auto cost=[&](const double* x,double* level,double* m){ p.levels(std::exp(x[0]),x[1],std::exp(x[2]),m); double g=0,q=0; const double weigh[4]={1,1,1,.8}; for(int w=0;w<4;w++)if(!h[w]){g+=weigh[w]*(r[w]-m[w]);q+=weigh[w];} g=q>0?g/q:0; double c=0; for(int w=0;w<4;w++){double e=m[w]+g-r[w]; if(h[w])e=std::max(0.,e+3); c+=weigh[w]*std::min(e*e,400+std::abs(e));} for(int j=0;j<3;j++){const double e=(x[j]-home[j])/pull[j];c+=e*e;} {const double e=(m[4]-m[0]-onset)/.6;c+=e*e;} *level=g; return c; };
    int seen=0; for(int w=0;w<4;w++)seen+=!h[w]; double best=1e30,x[3],m[5],lev=0,bx[3]={home[0],S0,std::log(Q0)};
    if(seen>=2) for(const double startSide:{-10.,0.,10.}) for(const double startLoss:{0.,1.}) { double y[3]={std::min(home[0]+startLoss,hi[0]),startSide,home[2]},step[3]={.5,5,.5},g,mm[5],c=cost(y,&g,mm); for(int it=0;it<60&&step[1]>.15;it++){ bool any=false; for(int j=0;j<3;j++)for(int d:{1,-1}){ double z[3]={y[0],y[1],y[2]}; z[j]=std::clamp(z[j]+d*step[j],lo[j],hi[j]); const double c2=cost(z,&g,mm); if(c2<c-1e-6){c=c2;y[j]=z[j];any=true;break;} } if(!any)for(double&s:step)s*=.5; } if(c<best){best=c;for(int j=0;j<3;j++)bx[j]=y[j];} }
    cost(bx,&lev,m); std::printf("%d %d %.4f %.3f %.4f %.3f",key,n,std::exp(bx[0])-p.own,bx[1],std::exp(bx[2])-std::exp(bx[0]),lev); for(int w=0;w<4;w++)std::printf(" %.2f",m[w]); for(int w=0;w<4;w++)std::printf(" %.2f",old[w]); std::printf(" %.3f",onset); std::puts(""); } }
