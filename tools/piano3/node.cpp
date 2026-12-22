// Plays the node: node out.f32 rate "param=value,..." then lines "time key vel off" on stdin
#include <chrono>
#include <cstdio>
#include <cstring>
#include <sstream>
#include "core/node_registry.h"
int main(int c,char**v){const auto&t=*wax::builtinNodes().find("piano3");double fs=atof(v[2]),secs=atof(v[3]);wax::Clock ck;wax::NodeContext x;x.sampleRate=fs;x.clock=&ck;std::vector<float>p;std::vector<int>s;for(auto&q:t.params){s.push_back((int)s.size());p.push_back((float)q.def);}
std::stringstream ss(c>4?v[4]:"");std::string e;while(std::getline(ss,e,',')){size_t k=e.find('=');int i=t.paramIndex(e.substr(0,k));if(i<0){fprintf(stderr,"no %s\n",e.c_str());return 1;}p[i]=(float)atof(e.c_str()+k+1);}
auto a=std::chrono::steady_clock::now();auto n=t.create(x);double made=std::chrono::duration<double>(std::chrono::steady_clock::now()-a).count();a=std::chrono::steady_clock::now();auto n2=t.create(x);double again=std::chrono::duration<double>(std::chrono::steady_clock::now()-a).count();
struct N{double t;int k;double v,off;};std::vector<N>ns;N q;while(scanf("%lf %d %lf %lf",&q.t,&q.k,&q.v,&q.off)==4)ns.push_back(q);
FILE*f=fopen(v[1],"wb");float l[128],r[128];float*o[]={l,r};double worst=0,total=0;int B=(int)(secs*fs/128);
for(int b=0;b<B;b++){double t0=b*128/fs,t1=(b+1)*128/fs;for(auto&m:ns){if(m.off>=t0&&m.off<t1){wax::NoteEvent e;e.type=wax::NoteType::Off;e.note=m.k;n->note(e);}if(m.t>=t0&&m.t<t1){wax::NoteEvent e;e.note=m.k;e.vel=m.v;n->note(e);}}
auto z=std::chrono::steady_clock::now();n->process(nullptr,o,128,p.data(),s.data());double d=std::chrono::duration<double>(std::chrono::steady_clock::now()-z).count();total+=d;if(b>120)worst=std::max(worst,d);for(int i=0;i<128;i++){float w[2]={l[i],r[i]};fwrite(w,4,2,f);}}
fclose(f);fprintf(stderr,"made %.2fs, again %.3fs, cpu %.1f%% of a core, worst block %.0f%% of its time, busy at end %d\n",made,again,100*total/secs,100*worst/(128/fs),n->busy());}
