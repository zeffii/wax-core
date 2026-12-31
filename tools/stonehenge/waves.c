// The stones as a flat (2-D) wave simulation, 1.2 cm grid: what two microphones a head's width apart at the centre hear of a click two metres
// in front. Arguments: grid step (m), seconds, how far the click is to the side (m, right positive). Reads plan.txt, writes rec.f32 and meta.txt.
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <omp.h>
int main(int c,char**v){double dx=atof(v[1]),T=atof(v[2]),side=c>3?atof(v[3]):0;double C=343,dt=dx/(C*sqrt(2));int N=(int)(36/dx)|1,steps=T/dt,h=N/2;
 float*p=calloc((size_t)N*N,4),*q=calloc((size_t)N*N,4);unsigned char*m=calloc((size_t)N*N,1);
 FILE*f=fopen("plan.txt","r");int ns;fscanf(f,"%d",&ns);
 for(int s=0;s<ns;s++){int n;fscanf(f,"%d",&n);double X[99],Y[99],a=1e9,b=-1e9,y0=1e9,y1=-1e9;for(int i=0;i<n;i++){fscanf(f,"%lf %lf",X+i,Y+i);a=fmin(a,X[i]);b=fmax(b,X[i]);y0=fmin(y0,Y[i]);y1=fmax(y1,Y[i]);}
  for(int j=h+y0/dx-1;j<=h+y1/dx+1;j++)for(int i=h+a/dx-1;i<=h+b/dx+1;i++){double x=(i-h)*dx,y=(j-h)*dx;int in=0;for(int k=0,l=n-1;k<n;l=k++)if((Y[k]>y)!=(Y[l]>y)&&x<(X[l]-X[k])*(y-Y[k])/(Y[l]-Y[k])+X[k])in=!in;if(in)m[(size_t)j*N+i]=1;}}
 // per-row lists of solid cells and wall cells
 int**sl=calloc(N,8),**wl=calloc(N,8),*sn=calloc(N,4),*wn=calloc(N,4);unsigned char**wk=calloc(N,8);
 for(int j=1;j<N-1;j++){sl[j]=malloc(4*N);wl[j]=malloc(4*N);wk[j]=malloc(N);for(int i=1;i<N-1;i++){size_t z=(size_t)j*N+i;if(m[z])sl[j][sn[j]++]=i;else{int k=m[z-1]+m[z+1]+m[z-N]+m[z+N];if(k){wk[j][wn[j]]=k;wl[j][wn[j]++]=i;}}}}
 int W=1.2/dx;float*g=malloc(4*N);for(int i=0;i<N;i++){int d=i<N-1-i?i:N-1-i;double u=d<W?1-(double)d/W:0;g[i]=exp(-u*u*u*0.09*dx/0.012);}
 double beta=0.004; // sarsen, close to rigid
 float upd[5],ls[5];for(int k=0;k<5;k++){double l=beta*k*sqrt(.5)/2;ls[k]=l;}
 int e=round(.09/dx),sx=h+(int)round(-2.0/dx),sy=h+(int)round(side/dx);double t0=6*dx/C*1.2,sg=1.3*dx/C;
 FILE*o=fopen("rec.f32","wb");float*rec=malloc(4L*steps*10);
 #pragma omp parallel
 for(int n=0;n<steps;n++){
  #pragma omp for schedule(static)
  for(int j=1;j<N-1;j++){float*restrict Q=q+(size_t)j*N;const float*P=p+(size_t)j*N,*U=P-N,*D=P+N;
   int nw=wn[j];float old[nw+1];for(int k=0;k<nw;k++)old[k]=Q[wl[j][k]];
   #pragma omp simd
   for(int i=1;i<N-1;i++)Q[i]=.5f*(P[i-1]+P[i+1]+U[i]+D[i])-Q[i];
   for(int k=0;k<nw;k++){int i=wl[j][k];float l=ls[wk[j][k]],r=Q[i]+old[k]+.5f*wk[j][k]*P[i];Q[i]=(r-(1-l)*old[k])/(1+l);}
   for(int k=0;k<sn[j];k++)Q[sl[j][k]]=0;
   if(j<W||j>=N-W){float a=g[j];for(int i=0;i<N;i++)Q[i]*=a;}
   for(int i=0;i<W;i++){Q[i]*=g[i];Q[N-1-i]*=g[i];}
  }
  #pragma omp single
  {double t=n*dt-t0;q[(size_t)sy*N+sx]+=exp(-t*t/(2*sg*sg));float*w=p;p=q;q=w;
   for(int s=0;s<2;s++){size_t z=(size_t)(h+(s?e:-e))*N+h;float*R=rec+n*10L+s*5;R[0]=p[z];R[1]=p[z+1];R[2]=p[z-1];R[3]=p[z+N];R[4]=p[z-N];}}
 }
 fwrite(rec,4,10L*steps,o);fclose(o);f=fopen("meta.txt","w");fprintf(f,"%.12g %.12g %.12g %.12g %d\n",dx,dt,t0,sg,steps);fclose(f);return 0;}
