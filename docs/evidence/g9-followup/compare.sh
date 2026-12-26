#!/bin/bash
set -eo pipefail
source /workspace/llvm18/activate
E=/workspace/review
B=/workspace/g9-build
C=/workspace/g9-release
N=$E/c19
cd /workspace/g9-candidate
f=tests/fixtures/wavetable_filesource.vital
dump() {
 "$1" dump "$f" >"$E/$2.json" 2>"$E/$2.stderr"
 sha256sum "$E/$2.json"
}
mix(){
 local cli="$1" common="$2" output="$3"
 clang++ -O3 -DNDEBUG "$cli/CMakeFiles/vcompat-preset.dir/tools/vcompat-preset/main.cpp.o" "$cli/src/core/libvcompat_core.a" "$common/CMakeFiles/vcompat_upstream.dir/third_party/vital/src/unity_build/common.cpp.o" "$cli/libvcompat_upstream.a" -o "$E/$output"
 dump "$E/$output" "$output"
}
sha256sum "$f" tests/goldens/{,ubuntu-24.04/}clang/wavetable_filesource.state.json
dump "$B/vcompat-preset" base18
dump "$C/vcompat-preset" candidate18
dump "$N/vcompat-preset" candidate19
mix "$C" "$N" c18-common19
mix "$N" "$C" c19-common18
GLIBC_TUNABLES=glibc.cpu.hwcaps=-AVX2,-FMA dump "$C/vcompat-preset" c18-no-fma
GLIBC_TUNABLES=glibc.cpu.hwcaps=-AVX2,-FMA dump "$N/vcompat-preset" c19-no-fma
python3 - <<'PY'
import json
a,b=[json.load(open('/workspace/review/candidate%d.json'%n)) for n in (18,19)]
def compare(a,b,path=''):
 if a==b:return
 if isinstance(a,dict):
  for k in a.keys()|b.keys(): compare(a.get(k),b.get(k),path+'/'+k)
 elif isinstance(a,list):
  assert len(a)==len(b)
  if all(isinstance(x,str) for x in a):
   d=[i for i,(x,y) in enumerate(zip(a,b)) if x!=y]
   print(path,len(d),'of',len(a),'changed',d[:10])
  else:
   for i,(x,y) in enumerate(zip(a,b)): compare(x,y,path+'/'+str(i))
 else:print(path,'differs')
compare(a,b)
PY
