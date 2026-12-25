# SPDX-License-Identifier: AGPL-3.0-only
# Random sounds with constantly moving modulation, many of them cyclic, played from MIDI files (silence before the first note, chords,
# more notes than voices, wheel, bend and pressure), rendered by two builds of compat-render and compared byte for byte.
# python3 -I moving_sounds.py FIRST_COMPAT_RENDER SECOND_COMPAT_RENDER FIXTURES AN_EMPTY_FOLDER NUMBER [SEED]
import concurrent.futures as cf, filecmp, json, os, random, struct, subprocess, sys
A,B,F,W,N=sys.argv[1:6]; N=int(N); random.seed(int(sys.argv[6]) if len(sys.argv)>6 else 44); R=random.uniform; C=random.choice
SOURCES=['lfo_1','lfo_2','lfo_3','lfo_4','random_1','random_2','env_2','env_3','note','velocity','aftertouch','slide','mod_wheel','pitch_wheel','macro_control_1','macro_control_2','random','stereo','note_in_octave','lift']
VOICE=['voice_transpose','voice_tune','portamento_time','portamento_slope','pitch_bend_range']
def destination():
    k=random.random()
    if k<.3: return C(VOICE)
    if k<.55: return f'modulation_{random.randrange(1,13)}_'+C(['amount','power'])
    if k<.65: return C(['lfo_1_frequency','lfo_2_frequency','lfo_1_phase','env_2_attack','env_1_release','random_1_frequency','lfo_3_fade_time'])
    if k<.75: return C(['filter_1_cutoff','filter_1_resonance','filter_2_cutoff','filter_1_drive','chorus_dry_wet','delay_feedback','distortion_drive'])
    return f'osc_{random.randrange(1,4)}_'+C(['wave_frame','spectral_morph_amount','distortion_amount','transpose','tune','level','pan','unison_detune','frame_spread','spectral_morph_spread','phase','stereo_spread','distortion_phase'])
def var(n):
    o=[n&127]; n>>=7
    while n: o.insert(0,(n&127)|128); n>>=7
    return bytes(o)
def midi(path,start,seconds):
    e=[]; t=start
    while t<start+seconds:
        notes=random.sample(range(30,80),random.choice([1,3,4,5,10])); length=R(.05,.9)
        for n in notes: e.append((t,bytes([0x90,n,random.randrange(1,128)]))); e.append((t+length,bytes([0x80,n,random.randrange(128)])))
        t+=R(.05,.6)
    for _ in range(40):
        e.append((R(0,start+seconds),C([bytes([0xb0,1,random.randrange(128)]),bytes([0xe0,random.randrange(128),random.randrange(128)]),bytes([0xd0,random.randrange(128)]),bytes([0xb0,64,C([0,127])]),bytes([0xb0,74,random.randrange(128)])])))
    e.append((start+seconds+.9,bytes([0xb0,64,0]))); e.sort(key=lambda x:x[0]); d=b''; last=0
    for t,m in e: k=int(t*960); d+=var(k-last)+m; last=k
    d+=b'\0\xff\x2f\0'; open(path,'wb').write(b'MThd'+struct.pack('>IHHH',6,0,1,480)+b'MTrk'+struct.pack('>I',len(d))+d)
jobs=[]
for n in range(N):
    d=json.load(open(f'{F}/'+C(['osc_three_unison','wavetable_custom','wavetable_modifiers','osc_basic','wavetable_filesource'])+'.vital')); s=d['settings']
    for o in '123':
        p=f'osc_{o}_'
        s[p+'on']=float(o=='1' or random.random()<.5); s[p+'level']=R(.3,.8); s[p+'spectral_morph_type']=float(random.randrange(12)); s[p+'spectral_morph_amount']=R(0,1)
        s[p+'spectral_unison']=float(random.randrange(2)); s[p+'distortion_type']=float(random.randrange(13)); s[p+'distortion_amount']=R(0,1); s[p+'wave_frame']=R(0,256)
        s[p+'unison_voices']=float(C([1,1,2,3,4,7])); s[p+'random_phase']=C([0.,1.]); s[p+'unison_detune']=R(0,8); s[p+'midi_track']=float(random.random()<.9)
    s['polyphony']=float(C([1,2,4,6,8,16])); s['legato']=float(random.random()<.3); s['portamento_time']=C([-10.,R(-8,0)]); s['filter_1_on']=float(random.randrange(2)); s['chorus_on']=float(random.random()<.3)
    s['macro_control_1']=R(0,1); s['macro_control_2']=R(0,1); s['oversampling']=float(C([0,1,1,2]))
    for l in '1234': s[f'lfo_{l}_sync']=float(random.randrange(2)); s[f'lfo_{l}_frequency']=R(-3,5); s[f'lfo_{l}_sync_type']=float(random.randrange(5)); s[f'lfo_{l}_keytrack_transpose']=0.
    mods=[]; used=random.randrange(1,13)
    for m in range(64):
        if m<used:
            mods.append({'source':C(SOURCES),'destination':destination()}); s[f'modulation_{m+1}_amount']=R(-1,1); s[f'modulation_{m+1}_power']=C([0.,R(-8,8)]); s[f'modulation_{m+1}_bipolar']=float(random.randrange(2)); s[f'modulation_{m+1}_stereo']=float(random.random()<.2)
        else: mods.append({'source':'','destination':''})
    s['modulations']=mods
    f=f'{W}/moving{n}.vital'; json.dump(d,open(f,'w')); midi(f[:-5]+'mid',C([0.,0.,R(0,.5),R(1,3)]),2.); jobs.append((n,f,*C([(48000,64),(48000,128),(44100,512),(96000,128),(48000,1024)])))
def run(j):
    n,f,rate,block=j; out=[]
    for k,exe in enumerate((A,B)):
        w=f'{W}/{n}-{k}.wav'; r=subprocess.run([exe,'--preset',f,'--midi',f[:-5]+'mid','--out',w,'--rate',str(rate),'--block',str(block),'--tail','0.6','--deterministic','--allow-silence','--max-peak-dbfs','200'],capture_output=True,text=True); out.append((r.returncode,w))
    codes=[c for c,_ in out]; ok=codes[0]==0; same=codes[0]==codes[1] and (not ok or filecmp.cmp(out[0][1],out[1][1],shallow=False)); size=os.path.getsize(out[0][1]) if ok else 0
    loud=ok and any(open(out[0][1],'rb').read()[200:])
    for _,w in out:
        if os.path.exists(w): os.remove(w)
    return f,same,codes,size,loud
with cf.ThreadPoolExecutor(int(os.environ.get('P','4'))) as ex: res=list(ex.map(run,jobs))
played=[r for r in res if r[2][0]==0]; bad=[r for r in res if not r[1]]
print(f'{N} random moving sounds; {len(played)} play ({sum(r[4] for r in played)} not silent), {len(res)-len(played)} are refused or fail; {sum(r[3] for r in played)} bytes compared')
print('different:',len(bad))
for r in bad[:20]: print(r)
for r in res:
    if r[2][0]!=0: print('not played',os.path.basename(r[0]),r[2])
