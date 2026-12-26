import os,subprocess as sp,shlex,hashlib
from pathlib import Path
base=Path('/workspace/g9-release')
p=Path('/workspace/review')
env=dict(os.environ,LD_LIBRARY_PATH=str(p/'llvm19/usr/lib/x86_64-linux-gnu')+':'+os.environ['LD_LIBRARY_PATH'])
for tag,b in [('18',base),('19',p/'c19')]:
 cmd=next(shlex.split(l) for l in sp.check_output(['ninja','-C',b,'-t','commands','vcompat-preset'],text=True).splitlines() if l.endswith('unity_build/common.cpp'))
 obj=p/('strict'+tag+'.o')
 cli=p/('strict'+tag)
 sp.run(cmd[:cmd.index('-MD')]+['-fno-fast-math','-ffp-contract=off','-c',cmd[-1],'-o',obj],env=env,check=True)
 sp.run(['clang++',base/'CMakeFiles/vcompat-preset.dir/tools/vcompat-preset/main.cpp.o',base/'src/core/libvcompat_core.a',obj,base/'libvcompat_upstream.a','-o',cli],check=True)
 data=sp.check_output([cli,'dump','tests/fixtures/wavetable_filesource.vital'])
 print(tag,hashlib.sha256(data).hexdigest(),flush=True)
