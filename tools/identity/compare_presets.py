# SPDX-License-Identifier: AGPL-3.0-only
# Renders the engine's own generated presets and random variations of them with two builds of compat-render and compares every sample.
# python3 -I compare_presets.py PINNED_COMPAT_RENDER TRIAL_COMPAT_RENDER FIXTURES AN_EMPTY_FOLDER NUMBER_OF_RANDOM_PRESETS
import json, os, random, subprocess, sys, glob, filecmp, concurrent.futures as cf
A,B,F,W,N=sys.argv[1:6]; N=int(N); random.seed(8)
jobs=[]
files=sorted(glob.glob(F+'/*.vital')+glob.glob(F+'/parity/**/*.vital',recursive=True))
for k,f in enumerate(files): jobs.append((f,[(48000,128),(44100,64),(96000,512)][k%3]))
bases=['osc_three_unison','wavetable_custom','wavetable_modifiers','osc_basic','wavetable_filesource']
R=random.uniform
for n in range(N):
    d=json.load(open(f'{F}/{bases[n%5]}.vital')); s=d['settings']
    for o in '123':
        p=f'osc_{o}_'
        s[p+'on']=float(o=='1' or random.random()<.6); s[p+'level']=R(.3,.8)
        s[p+'spectral_morph_type']=float(random.randrange(12)); s[p+'spectral_morph_amount']=R(0,1); s[p+'spectral_morph_spread']=random.choice([0.,R(-.5,.5)])
        s[p+'spectral_unison']=float(random.randrange(2)); s[p+'distortion_type']=float(random.randrange(13)); s[p+'distortion_amount']=R(0,1)
        s[p+'wave_frame']=R(0,256); s[p+'frame_spread']=random.choice([0.,R(-128,128)]); s[p+'unison_voices']=float(random.choice([1,1,2,3,4,7,8,16]))
        s[p+'transpose']=float(random.randrange(-24,25)); s[p+'random_phase']=random.choice([0.,1.]); s[p+'stack_style']=float(random.randrange(11)); s[p+'unison_detune']=R(0,8)
    s['polyphony']=float(random.choice([2,4,8]))
    for l in '1234': s[f'lfo_{l}_sync']=0.; s[f'lfo_{l}_frequency']=R(-3,4)
    mods=[]
    for m in range(64):
        x={'source':'','destination':''}
        if m<random.randrange(9):
            x={'source':random.choice(['lfo_1','lfo_2','lfo_3','lfo_4','env_2','random_1','velocity','note']),
               'destination':f'osc_{random.randrange(1,4)}_'+random.choice(['wave_frame','spectral_morph_amount','distortion_amount','transpose','level','unison_detune','frame_spread'])}
            s[f'modulation_{m+1}_amount']=R(-1,1)
        mods.append(x)
    s['modulations']=mods
    f=f'{W}/random{n}.vital'; json.dump(d,open(f,'w')); jobs.append((f,random.choice([(48000,64),(48000,128),(44100,512),(96000,128)])))
def run(j):
    n,(f,(rate,block))=j; out=[]
    for k,exe in enumerate((A,B)):
        w=f'{W}/{n}-{k}.wav'
        r=subprocess.run([exe,'--preset',f,'--out',w,'--notes','C2,G2,C3,Eb3,G3','--rate',str(rate),'--block',str(block),'--length','2','--tail','0.6','--deterministic','--allow-silence','--max-peak-dbfs','200'],capture_output=True,text=True)
        out.append((r.returncode,w))
    codes=[c for c,_ in out]; same=codes[0]==codes[1] and (codes[0]!=0 or filecmp.cmp(out[0][1],out[1][1],shallow=False))
    size=os.path.getsize(out[0][1]) if codes[0]==0 else 0
    for _,w in out:
        if os.path.exists(w): os.remove(w)
    return f,same,codes,size
with cf.ThreadPoolExecutor(4) as ex: res=list(ex.map(run,enumerate(jobs)))
played=[r for r in res if r[2][0]==0]
print(f'{len(files)} generated presets and {N} random variations; {len(played)} play, {len(res)-len(played)} are refused by both or fail; {sum(r[3] for r in played)} bytes compared')
bad=[r for r in res if not r[1]]
print('different:',len(bad))
for r in bad[:20]: print(r)
for r in res:
    if r[2][0]!=0: print('not played',os.path.basename(r[0]),r[2])
