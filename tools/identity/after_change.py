# SPDX-License-Identifier: AGPL-3.0-only
# The sound after a change of preset, new revision against old: the new one plays sound A, changes to B while keys are held, struck and
# released; the old one starts B in an empty host at the moment the new one does, with the keys held then. From the end of the change on both must
# be equal, bit for bit. Compile play_changes.cpp once with each revision:
#   g++ -O2 -std=c++17 -I REVISION/include play_changes.cpp BUILD/src/core/libvcompat_core.a BUILD/libvcompat_upstream.a -lpthread -o NAME
# python3 -I after_change.py OLD_PLAY NEW_PLAY FOLDER_OF_PRESETS AN_EMPTY_FOLDER NUMBER [SEED]
import concurrent.futures as cf, glob, os, random, subprocess, sys
OLD,NEW,P,W,N=sys.argv[1:6]; random.seed(int(sys.argv[6]) if len(sys.argv)>6 else 5); presets=sorted(glob.glob(P+'/*.vital')); BLOCK=128
def job(k):
    r=random.Random(k*7919+SEED); a,b=r.choice(presets),r.choice(presets); change=r.randrange(60,200)*BLOCK; start=change+BLOCK; end=change+400*BLOCK
    first=r.sample(range(36,84),r.randrange(0,6)); new=[f'L 0 {a}']; old=[]; held=[]
    for n in first: new.append(f'E {r.randrange(0,2000)} 144 {n} {r.randrange(30,128)}')
    vel={int(l.split()[3]):int(l.split()[4]) for l in new[1:]}; wheel=r.random()<.4; bend=r.random()<.4
    if wheel: v=r.randrange(128); new.append(f'E 3000 176 1 {v}')
    if bend: x=r.randrange(128); new.append(f'E 3001 224 {x} {r.randrange(128)}')
    ctrl=[' '.join(l.split()[2:]) for l in new if l.split()[1] in('3000','3001')]
    new.append(f'L {change} {b}'); struck={}; at=0
    for n in list(vel):
        if r.random()<.3: new.append(f'E {change+r.randrange(0,120)} 128 {n} 0'); del vel[n]
    for n in r.sample(range(36,84),r.randrange(0,4)):
        if n in first: continue  # its release could belong to either note
        at+=r.randrange(1,30); struck[n]=r.randrange(30,128); new.append(f'E {change+at} 144 {n} {struck[n]}')
    # as MidiAdapter::replay does it: bend, wheel, held notes upwards, then the new ones in their order
    for c in sorted(ctrl,key=lambda c:c.split()[0]!='224'): old.append(f'E {start} {c}')
    for n in sorted(vel): old.append(f'E {start} 144 {n} {vel[n]}')
    for n in struck: old.append(f'E {start} 144 {n} {struck[n]}')
    old=[f'L {start} {b}']+old; t=change+20*BLOCK; keys=list(vel)+list(struck); tail=[]
    while t<end-60*BLOCK:
        t+=r.randrange(200,5000); n=r.randrange(36,84); tail.append(f'E {t} 144 {n} {r.randrange(1,128)}'); tail.append(f'E {t+r.randrange(300,9000)} 128 {n} 0')
        if keys and r.random()<.5: tail.append(f'E {t+7} 128 {keys.pop()} 0')
        if r.random()<.3: tail.append(f'E {t+9} 176 {r.choice([1,74])} {r.randrange(128)}')
    out=[]
    for name,exe,s in(('o',OLD,old),('n',NEW,new)):
        f=f'{W}/{k}{name}'; open(f+'.txt','w').write('\n'.join(s+tail+[f'END {end}'])); c=subprocess.run([exe,f+'.txt',f+'.raw',str(BLOCK)],capture_output=True,text=True); out.append((c.returncode,open(f+'.raw','rb').read() if c.returncode==0 else b'')); os.path.exists(f+'.raw') and os.remove(f+'.raw')
    x=(change+480+BLOCK)*8; o,n=out[0][1],out[1][1]
    return a,b,[c for c,_ in out],o[x:]==n[x:],len(o)-x,any(o[x:]),o[start*8:x]!=n[start*8:x]
SEED=random.randrange(1<<30)
with cf.ThreadPoolExecutor(int(os.environ.get('P','4'))) as e: R=list(e.map(job,range(int(N))))
played=[r for r in R if r[2]==[0,0]]; bad=[r for r in played if not r[3]]
print(f'{len(R)} changes between random pairs of {len(presets)} presets; {len(played)} play ({sum(r[5] for r in played)} not silent), {len(R)-len(played)} contain a refused preset; {sum(r[4] for r in played)} bytes compared after the change')
print('different after the change:',len(bad)); [print(' ',os.path.basename(r[0]),'to',os.path.basename(r[1])) for r in bad[:10]]
print('the fade-in differs, as it should, in',sum(r[6] for r in played if r[5]))
sys.exit(bool(bad) or not played)
