// SPDX-License-Identifier: AGPL-3.0-only
#define main bench_entry
#include "tests/bench/bench_engine.cpp"
#undef main
#include <fstream>
int main(int argc, char** argv) {
  if (argc!=5) return 1;
  int rate=std::atoi(argv[1]), mode=std::atoi(argv[2]), frames=std::atoi(argv[3]);
  std::vector<uint8_t> bytes;
  if (mode < 0) {
    std::ifstream in(argv[4],std::ios::binary);
    bytes.assign(std::istreambuf_iterator<char>(in),{});
  } else {
    Scenario s{"delay",{60},{{"oversampling",double(mode)},{"delay_on",1},{"delay_sync",0},
      {"delay_frequency",6.37},{"delay_dry_wet",0.7},{"delay_feedback",mode%2?-.83:.83},
      {"filter_1_on",1},{"filter_1_model",6},{"chorus_on",1},{"flanger_on",1}}};
    bytes=presetBytes(s);
  }
  EngineHost::Options options;
  options.deterministicSeeds=true;
  options.seedBase=812;
  EngineHost h(options);
  if (!h.prepare(rate,512) || !loadAndWait(h,bytes)) return 2;
  Stereo buf(512);
  int sizes[]={1,127,128,129,255,256,511,512};
  double peak=0;
  for (int i=0,done=0;done<frames;++i) {
    int n=std::min(sizes[i%8],frames-done);
    std::vector<MidiEvent> ev;
    if (i==0 || i==13) ev=noteOns({36,53,60,67});
    if (i==10 || i==21) for (auto k:{36,53,60,67}) ev.push_back(makeMidiEvent(0,0x80,k,0));
    h.process(buf.ptrs,n,ev.data(),int(ev.size()));
    for(auto p:buf.ptrs){
      for(int k=0;k<n;++k){if(!std::isfinite(p[k]))return 3;peak=std::max(peak,std::abs(double(p[k])));}
      if(fwrite(p,sizeof(float),n,stdout)!=size_t(n))return 4;
    }
    done+=n;
  }
  fprintf(stderr,"peak=%g",peak);
}
