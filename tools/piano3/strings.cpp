// Prototype of the Piano 3 string and hammer: every partial of every string is one decaying oscillator, coupled through the bridge.
// in: header doubles then per oscillator: lambda(re,im per s) p(re,im) q(re,im) r(re,im); out: bridge force and hammer force, 48 kHz.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>
using V=std::vector<float>;
int main(int c,char**v){FILE*f=fopen(v[1],"rb");double h[8];if(fread(h,8,8,f)!=8)return 1;int N=(int)h[0];double fs=48000,secs=h[1],m=h[2],K=h[3],p=h[4],v0=h[5],hy=h[6];const int S=4;
std::vector<double> d(8*N);if(fread(d.data(),8,8*N,f)!=(size_t)8*N)return 1;fclose(f);int P=(N+7)/8*8;
V sr(P),si(P),cr(P),ci(P),Cr(P),Ci(P),pr(P),pi(P),qr(P),qi(P),rr(P),ri(P);std::vector<double> late(N);
for(int i=0;i<N;i++){double a=d[8*i],b=d[8*i+1];double e=exp(a/fs/S);cr[i]=e*cos(b/fs/S);ci[i]=e*sin(b/fs/S);e=exp(a/fs);Cr[i]=e*cos(b/fs);Ci[i]=e*sin(b/fs);pr[i]=d[8*i+2]/fs/S;pi[i]=d[8*i+3]/fs/S;qr[i]=d[8*i+4];qi[i]=d[8*i+5];rr[i]=d[8*i+6];ri[i]=d[8*i+7];}
int T=(int)(secs*fs);V out(2*T);double yh=0,vh=v0,ys=0,F=0;bool on=true;int t=0;auto t0=std::chrono::steady_clock::now();
for(;t<T&&on;t++){double acc=0,fa=0;for(int u=0;u<S;u++){float vs=0;float f1=(float)F;
 for(int i=0;i<P;i++){float a=sr[i]*cr[i]-si[i]*ci[i]+pr[i]*f1,b=sr[i]*ci[i]+si[i]*cr[i]+pi[i]*f1;sr[i]=a;si[i]=b;}
 float L[8]={};for(int i=0;i<P;i+=8)for(int j=0;j<8;j++)L[j]+=sr[i+j]*qr[i+j]-si[i+j]*qi[i+j];for(float x:L)vs+=x;
 double dt=1/fs/S,x=yh-ys;F=x>0?K*pow(x,p)*std::fmax(0.,1+hy*(vh-vs)):0;vh-=F/m*dt;yh+=vh*dt;ys+=vs*dt;fa+=F;
 }
 float B=0;for(int i=0;i<P;i++)B+=sr[i]*rr[i]-si[i]*ri[i];acc=B;out[2*t]=(float)acc;out[2*t+1]=(float)(fa/S);
 if(t>40&&yh-ys<-1e-3)on=false;if(t>(int)(.03*fs))on=false;}
int contact=t;if(c>3){f=fopen(v[3],"wb");float q=t;fwrite(&q,4,1,f);fwrite(sr.data(),4,N,f);fwrite(si.data(),4,N,f);fclose(f);if(secs<.05)return 0;}
for(;t<T;t++){float L[8]={};for(int i=0;i<P;i+=8)for(int j=0;j<8;j++){int k=i+j;float a=sr[k]*Cr[k]-si[k]*Ci[k],b=sr[k]*Ci[k]+si[k]*Cr[k];sr[k]=a;si[k]=b;L[j]+=a*rr[k]-b*ri[k];}float B=0;for(float x:L)B+=x;out[2*t]=B;}
double el=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();fprintf(stderr,"%d osc, contact loop %.1f ms, %.2f%% cpu\n",N,contact/48.,100*el/secs);
f=fopen(v[2],"wb");fwrite(out.data(),4,out.size(),f);fclose(f);}
