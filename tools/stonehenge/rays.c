// The same stones for the high frequencies: rays from the source, some mirrored and some scattered by the rough faces, and the energy that
// passes the centre by time and direction. Arguments: how many rays, how far the source is to the side (m, right positive). Reads plan.txt, writes rays.f64.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <omp.h>
#define FS 48000
#define ND 16
static double X[200][99],Y[200][99],cx[200],cy[200],cr[200];static int np[200],ns;
int main(int c,char**v){long NR=atol(v[1]);double side=c>2?atof(v[2]):0;double sc=.3,al=.03,rr=.25,C=343;int NB=.9*FS;FILE*f=fopen("plan.txt","r");fscanf(f,"%d",&ns);
 for(int s=0;s<ns;s++){fscanf(f,"%d",np+s);for(int i=0;i<np[s];i++){fscanf(f,"%lf %lf",&X[s][i],&Y[s][i]);cx[s]+=X[s][i]/np[s];cy[s]+=Y[s][i]/np[s];}for(int i=0;i<np[s];i++)cr[s]=fmax(cr[s],hypot(X[s][i]-cx[s],Y[s][i]-cy[s]));}
 double*H=calloc((size_t)NB*ND,8);
 #pragma omp parallel
 {unsigned short sd[3]={1,omp_get_thread_num(),7};
 #pragma omp for schedule(dynamic,1000)
 for(long r=0;r<NR;r++){double x=-2,y=side,a=2*M_PI*(r+erand48(sd))/NR,ux=cos(a),uy=sin(a),L=0,e=1;
  for(int b=0;b<400&&L<C*.88;b++){double best=1e9,nx=0,ny=0;
   for(int s=0;s<ns;s++){double dx=cx[s]-x,dy=cy[s]-y,pr=dx*ux+dy*uy,q=dx*uy-dy*ux;if(fabs(q)>cr[s]||pr<-cr[s]||pr-cr[s]>best)continue;
    for(int k=0,l=np[s]-1;k<np[s];l=k++){double ex=X[s][k]-X[s][l],ey=Y[s][k]-Y[s][l],D=ux*ey-uy*ex;if(fabs(D)<1e-12)continue;double wx=X[s][l]-x,wy=Y[s][l]-y,t=(wx*ey-wy*ex)/D,w=(wx*uy-wy*ux)/D;if(t>1e-6&&t<best&&w>=0&&w<=1){best=t;double h=hypot(ex,ey);nx=ey/h;ny=-ex/h;}}}
   double pr=-(x*ux+y*uy),q=fabs(x*uy-y*ux);
   if(b>0&&q<rr&&pr>0&&pr<best){int k=(L+pr)/C*FS,d=((int)floor(atan2(-uy,-ux)/(2*M_PI)*ND+.5)+ND)%ND;double w=e*2*sqrt(rr*rr-q*q);if(k<NB){
     #pragma omp atomic
     H[(size_t)k*ND+d]+=w;}}
   if(best>1e8)break;
   x+=ux*best;y+=uy*best;L+=best;double dn=ux*nx+uy*ny;if(dn>0){nx=-nx;ny=-ny;dn=-dn;}
   e*=1-al;
   if(erand48(sd)<sc){double s=2*erand48(sd)-1,k=sqrt(1-s*s);ux=k*nx-s*ny;uy=k*ny+s*nx;}else{ux-=2*dn*nx;uy-=2*dn*ny;}
   x+=nx*1e-6;y+=ny*1e-6;}}}
 f=fopen("rays.f64","wb");fwrite(H,8,(size_t)NB*ND,f);return 0;}
