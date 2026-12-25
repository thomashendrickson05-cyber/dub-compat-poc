import glob,subprocess as sp,hashlib,sys,pathlib
p=pathlib.Path(__file__).resolve().parent
cases=[(48000,-1,48000,x) for x in sorted(glob.glob('tests/fixtures/*.vital')) if 'version_2_0' not in x]
rates=[1000,8000,11025,16000,22050,24000,32000,44100,48000,88200-1,88200,88201,96000,176399,176400,176401,192000,352799,352800,352801,384000]
cases.extend((r,m,600000 if r==48000 else 12288,'generated') for r in rates for m in range(4))
for r,m,n,f in cases:
 out=p/'audio'/('{}_{}_{}'.format(r,m,pathlib.Path(f).stem))
 args=[str(r),str(m),str(n),f]
 if sys.argv[1]=='base':
  a=sp.run([p/'base',*args],capture_output=True)
  print(*args,a.returncode,a.stderr.decode()[-140:],hashlib.sha256(a.stdout).hexdigest(),flush=True)
  if a.returncode==0 and len(a.stdout)==8*n:out.write_bytes(a.stdout)
 else:
  b=sp.run([p/'new',*args],capture_output=True)
  print(*args,b.returncode,b.stderr.decode()[-140:],hashlib.sha256(b.stdout).hexdigest(),'MATCH' if out.exists() and b.returncode==0 and out.read_bytes()==b.stdout else 'CHECK',flush=True)
