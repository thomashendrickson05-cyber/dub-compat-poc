# SPDX-License-Identifier: AGPL-3.0-only
import subprocess,json,math,struct,collections
def table(path):
 data=subprocess.run([path+'/vcompat-preset','dump-waves','tests/fixtures/wavetable_filesource.vital'],capture_output=True,check=True)
 return json.loads(data.stdout)['wavetables'][0]['frame_data']
def bits(x):
 u=struct.unpack('i',struct.pack('f',x))[0]
 return u if u>=0 else -2147483648-u
a,b=map(table,('/workspace/g9-release','/workspace/review/c19'))
assert len(a)==len(b)==257 and all(len(x)==2048 for x in a+b)
deltas=[(x-y,abs(bits(x)-bits(y))) for row,col in zip(a,b) for x,y in zip(row,col)]
print('count',len(deltas),'different',sum(k!=0 for x,k in deltas),'absolute peak',max(abs(x) for x,k in deltas),'RMS',math.sqrt(math.fsum(x*x for x,k in deltas)/len(deltas)),'max ULP',max(k for x,k in deltas))
print('most common ULP differences',collections.Counter(k for x,k in deltas).most_common(12))
