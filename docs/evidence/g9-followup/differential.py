import subprocess as sp,hashlib
path='tests/fixtures/wavetable_filesource.vital'
for r in (44100,48000,96000,192000):
 a,b=[sp.run(['/workspace/g9-validation/'+x,str(r),'-1',str(2*r),path],capture_output=True,check=True) for x in ('base','new')]
 assert len(a.stdout)==16*r and a.stdout==b.stdout
 print(r,2*r,a.stderr.decode(),b.stderr.decode(),hashlib.sha256(a.stdout).hexdigest(),'PCM bytes identical',flush=True)
