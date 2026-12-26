# SPDX-License-Identifier: AGPL-3.0-only
from pathlib import Path
from array import array
import subprocess as sp,hashlib,math
p=Path('/workspace/review')
n=p/'c19'
sp.run(['clang++','-std=c++17','-DNDEBUG','-O3','-I.','-Isrc/core','-Iinclude','docs/evidence/g9/audio.cpp',n/'src/core/libvcompat_core.a',n/'libvcompat_upstream.a','-o',p/'audio19'],check=True)
for name in ['wavetable_filesource','init','wavetable_custom']:
 args=['48000','-1','96000','tests/fixtures/'+name+'.vital']
 outputs=[sp.run([x,*args],capture_output=True,check=True).stdout for x in ('/workspace/g9-validation/new',p/'audio19')]
 a,b=[array('f',s) for s in outputs]
 assert len(a)==len(b)==192000
 d=[x-y for x,y in zip(a,b)]
 print(name,*(hashlib.sha256(s).hexdigest() for s in outputs),'changed',sum(x!=0 for x in d),'peak',max(map(abs,d)),'RMS',math.sqrt(math.fsum(x*x for x in d)/len(d)),flush=True)
