// SPDX-License-Identifier: AGPL-3.0-only
#define VCOMPAT_DEFINE_COUNTING_ALLOCATOR
#include "tools/common/counting_allocator.h"
#define main bench_main
#include "tests/bench/bench_engine.cpp"
#undef main
#include <malloc.h>
#include <fstream>
using Bytes=std::vector<uint8_t>;
Bytes readFixture(const char* path){
 std::ifstream in(path,std::ios::binary);
 if(!in)std::exit(4);
 return Bytes(std::istreambuf_iterator<char>(in),{});
}
void check(bool condition){if(!condition)std::exit(3);}
void play(EngineHost& h,int blocks){
 Stereo s(128);
 auto on=noteOns({60});
 for(int i=0;i<blocks;++i){
  { vcompat_alloc::AudioScope guard;
    h.process(s.ptrs,128,i?nullptr:on.data(),i?0:1); }
  for(auto p:s.ptrs)for(int j=0;j<128;++j)check(std::isfinite(p[j]));
 }
}
int main(){
 check(vcompat_alloc::available());
 puts("phase,index,rssMiB,highMiB,allocatedPlusMappedMiB,freeArenaMiB,allocs,frees");
 auto log=[](const char* phase,int i){
  auto m=mallinfo2(); auto a=vcompat_alloc::snapshot();
  printf("%s,%d,%.3f,%.3f,%.3f,%.3f,%llu,%llu\n",phase,i,currentRssMiB(),peakRssMiB(),(m.uordblks+m.hblkhd)/1048576.,m.fordblks/1048576.,(unsigned long long)a.allocations,(unsigned long long)a.frees);
  fflush(stdout);
 };
 std::vector<Bytes> inputs;
 for(int m=0;m<4;m++){
  Scenario s{"os",{60},{{"oversampling",double(m)},{"delay_on",1},{"filter_1_on",1},{"filter_1_model",6}}};
  inputs.push_back(presetBytes(s));
 }
 inputs.push_back(readFixture("/tmp/g9-three.vital"));
 inputs.push_back(readFixture("/tmp/g9-stereo.vital"));
 inputs.push_back(readFixture("tests/fixtures/init.vital"));
 log("inputs",0);
 for(int i=0;i<7;i++){
  {EngineHost h;check(h.prepare(48000,128)&&loadAndWait(h,inputs[i]));play(h,80);log("loaded",i);}
  log("destroyed",i);
 }
 {
  EngineHost h; check(h.prepare(48000,128));
  for(int i=0;i<56;++i){
   check(loadAndWait(h,inputs[i%7]));
   log("built",i);play(h,64);h.serviceRetired();log("retired",i);
  }
  for(int r:{1000,44100,88200,96000,176400,192000,352800,384000,48000}){
   check(h.prepare(r,128)&&h.waitForBuilds(180));
   auto result=h.takeLoadOutcomes();check(result.size()==1&&result[0].status==vcompat::LoadStatus::Built);
   play(h,64);log("reprepare",r);
  }
 }
 log("after_churn",0);
 malloc_trim(0);log("trimmed",0);
 {
  std::vector<std::unique_ptr<EngineHost>> hosts;
  for(int i=0;i<4;i++){
   auto& h=*hosts.emplace_back(std::make_unique<EngineHost>());
   check(h.prepare(48000,128)&&loadAndWait(h,inputs[i]));
   play(h,64);log("simultaneous",i+1);
  }
  std::vector<std::thread> threads;
  for(auto& h:hosts)threads.emplace_back(play,std::ref(*h),3750);
  for(auto& t:threads)t.join();
  log("played_four",4);
 }
 log("after_four",0);
 {
  EngineHost h;check(h.prepare(48000,128)&&loadAndWait(h,inputs[1]));
  play(h,375);
  log("seconds",0);
  for(int i=1;i<=20;++i){play(h,11250);log("seconds",30*i);}
 }
 log("final",0);malloc_trim(0);log("final_trim",0);
 auto a=vcompat_alloc::snapshot();check(a.allocations==0&&a.frees==0);
}
