# SPDX-License-Identifier: AGPL-3.0-only
import tempfile,json,hashlib
from pathlib import Path
from ledger import inspect,report
log=Path('docs/evidence/p5/fuzz_preset-run1.log').read_bytes()
print('Historical parser check only',inspect(log))
assert inspect(log)==((642803,6933),[])
def line(n):
    return f'#{n}: cov: 5 ft: 7 corp: 3 exec/s: 1 oom/timeout/crash: 0/0/0 time: 7s job: 1\n'.encode()
assert inspect(line(21)+line(23)[:-3])==((21,7),[])
assert inspect(line(21)+line(20))[1]
for fault in (b'1/0/0',b'0/1/0',b'0/0/1'):
    assert inspect(line(8).replace(b'0/0/0',fault))[1]
assert inspect(line(8)+b'ERROR: synthetic\n')[1]
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp)
    c=dict(revision='1'*40,binary_sha256='2'*64,target='fuzz_preset',purpose='simulation')
    (p/'campaign.json').write_text(json.dumps(c))
    def record(k,data,status='clean',identity=c):
        f=p/f'session-{k}'
        (f/'artifacts').mkdir(parents=True,exist_ok=True)
        (f/'run.log').write_bytes(data)
        e=dict(campaign=identity,status=status,exit=0 if status=='clean' else 130,
               log_sha256=hashlib.sha256(data).hexdigest())
        (f/'session.json').write_text(json.dumps(e))
    record(1,line(5)+line(12),'interrupted-reviewed')
    record(2,line(3))
    assert report(p)['reviewed_count']==15 and report(p)['hold']
    (p/'session-2/artifacts/example').touch()
    assert report(p)['reviewed_count']==12
    for data,identity in [(line(3),c),(line(4),dict(c,revision='a'*40))]:
        record(3,data,identity=identity)
        try:report(p)
        except ValueError:pass
        else:raise AssertionError('expected rejection')
print('Synthetic accounting, recovery and holds passed. Official executions = 0')
from checkpoint import checkpoint
import shutil
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp)
    w=p/'work'
    (w/'preset').mkdir(parents=True)
    (w/'artifacts').mkdir()
    (w/'preset'/'test').write_bytes(b'synthetic')
    (w/'run.log').write_bytes(line(117)+line(119)[:-5])
    (p/'campaign.json').write_text(json.dumps(c))
    checkpoint(p,w,1,'interrupted-reviewed',130)
    shutil.copytree(p/'session-0001'/'preset',p/'restored')
    assert (p/'restored'/'test').read_bytes()==b'synthetic'
    assert report(p)['reviewed_count']==117
    try:checkpoint(p,w,1,'clean',0)
    except ValueError:pass
    else:raise AssertionError('overwritten archive')
    print('Synthetic corpus restore and no-overwrite checks passed')
    (p/'session-0001'/'preset'/'test').write_bytes(b'changed')
    try:report(p)
    except ValueError:pass
    else:raise AssertionError('accepted modified corpus')
    print('Modified checkpoint rejected')
