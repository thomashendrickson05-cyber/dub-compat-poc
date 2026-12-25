// SPDX-License-Identifier: AGPL-3.0-only
#define main bench_entry
#include "tests/bench/bench_engine.cpp"
#undef main
#include <ctime>
static double cpu() {
  timespec t{};
  if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)) std::abort();
  return t.tv_sec*1e6+t.tv_nsec/1e3;
}
int main() {
  auto all=scenarios();
  all.push_back({"delay_comb",kChord8,{{"filter_1_model",6},{"filter_1_on",1},
    {"delay_on",1},{"delay_sync",0},{"delay_frequency",5.375},{"delay_feedback",0.8}}});
  for(int i:{4,5,8}){
    EngineHost::Options opt;
    opt.deterministicSeeds=true;
    opt.seedBase=812;
    EngineHost h(opt);
    auto s=all[i];
    if(!h.prepare(48000,128)||!loadAndWait(h,presetBytes(s)))return 2;
    Stereo b(128);
    auto ev=noteOns(s.notes);
    h.process(b.ptrs,128,ev.data(),int(ev.size()));
    for(int j=1;j<375;j++)h.process(b.ptrs,128,nullptr,0);
    const double start=cpu();
    for(int j=0;j<1875;j++)h.process(b.ptrs,128,nullptr,0);
    printf("%s %.5f\n",s.name,(cpu()-start)/1875.);
  }
}
