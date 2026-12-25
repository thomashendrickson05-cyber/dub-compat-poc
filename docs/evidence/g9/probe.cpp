#define main original_main
#include "tests/bench/bench_engine.cpp"
#undef main
#include <fstream>
#include <malloc.h>
#ifdef PROFILE
void dump();
#endif
int main(int argc,char**argv){
 auto s=scenarios().at(atoi(argv[1]));
 auto bytes=presetBytes(s);
 if(argc>3){std::ifstream f(argv[3],std::ios::binary);bytes.assign(std::istreambuf_iterator<char>(f),{});if(bytes.empty())return 2;}
 double base=currentRssMiB();
 auto snap=[&](const char* phase,int i){
 auto a=mallinfo2();
 printf("%s,%d,%.3f,%.3f,%.3f\n",phase,i,currentRssMiB()-base,peakRssMiB()-base,(a.uordblks+a.hblkhd)/1048576.);
 fflush(stdout);
 };
 snap("start",0);
 std::vector<std::unique_ptr<EngineHost>> hs;
 Stereo buf(128);auto on=noteOns(s.notes);
 for(int i=1;i<=abs(atoi(argv[2]));i++){
 auto& h=*hs.emplace_back(std::make_unique<EngineHost>());
 if(!h.prepare(48000,128))return 3;
 snap("prepare",i);
 for(int j=0;j<(atoi(argv[2])<0?6:1);j++){
 if(!loadAndWait(h,j?presetBytes(s,j):bytes))return 4;
 snap("built",j);
 h.process(buf.ptrs,128,on.data(),int(on.size()));
 snap("firstBlock",j);
 for(int b=1;b<750;b++)h.process(buf.ptrs,128,nullptr,0);
 snap("played",i);
 if(atoi(argv[2])<0){h.serviceRetired();snap("serviced",j);}
 }
 }
#ifdef PROFILE
 dump();
#endif
 hs.clear();snap("destroyed",0);
}
