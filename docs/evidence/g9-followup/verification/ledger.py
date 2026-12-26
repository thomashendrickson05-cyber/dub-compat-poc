# SPDX-License-Identifier: AGPL-3.0-only
"""Read-only G2 evidence reconciliation. Does not execute a target."""
import hashlib
import json
from pathlib import Path
import re
import sys

PARENT = re.compile(rb'^#(\d+): cov: .*?oom/timeout/crash: (\d+)/(\d+)/(\d+) time: (\d+)s(?: .*)?$')
FLAGS = re.compile(rb'ERROR:|runtime error:|SUMMARY: .*Sanitizer|FUZZ_NONFINITE|Test unit written|DEADLYSIGNAL')

def inspect(data):
    previous = None
    reasons = []
    for line in data.splitlines(keepends=True):
        if FLAGS.search(line):
            reasons.append('diagnostic or artifact')
        if not line.endswith(b'\n'):
            continue  # a killed process can leave a partial last record
        m = PARENT.fullmatch(line.rstrip(b'\r\n'))
        if not m:
            if re.match(rb'^#\d+: cov:',line):
                reasons.append('unrecognized parent line')
            continue
        n,oom,timeout,crash,elapsed = map(int,m.groups())
        if previous is not None and (previous[0]>n or previous[1]>elapsed):
            reasons.append('counter reset')
        if oom or timeout or crash:
            reasons.append('resource or crash counter')
        previous = n,elapsed
    if previous is None:
        reasons.append('no complete parent record')
    return previous,sorted(set(reasons))

def report(root):
    manifest=json.loads((root/'campaign.json').read_text())
    if not (re.fullmatch('[0-9a-f]{40}',manifest['revision']) and
            re.fullmatch('[0-9a-f]{64}',manifest['binary_sha256']) and
            manifest['target']=='fuzz_preset'):
        raise ValueError('invalid campaign identity')
    seen=set()
    total=0
    rows=[]
    for folder in sorted(root.glob('session-*')):
        entry=json.loads((folder/'session.json').read_text())
        data=(folder/'run.log').read_bytes()
        digest=hashlib.sha256(data).hexdigest()
        last,flags=inspect(data)
        if entry['campaign']!=manifest or entry['log_sha256']!=digest or digest in seen:
            raise ValueError('identity mismatch, modified log or duplicate session')
        if 'files' in entry:
            actual={str(p.relative_to(folder)):hashlib.sha256(p.read_bytes()).hexdigest()
                    for p in folder.rglob('*') if p.is_file() and p!=folder/'session.json'}
            if actual!=entry['files']:
                raise ValueError('archive contents changed')
        elif manifest['purpose']!='simulation':
            raise ValueError('missing archive inventory')
        seen.add(digest)
        if entry['status'] not in ('clean','interrupted-reviewed'):
            flags.append('session needs review')
        if entry['status']=='clean' and entry['exit']!=0:
            flags.append('nonzero exit')
        if any((folder/'artifacts').iterdir()):
            flags.append('artifacts')
        rows.append(dict(session=folder.name,last=last,review=flags))
        if not flags:
            total+=last[0]
    return dict(sessions=rows,reviewed_count=total,remaining=max(0,10000000-total),
                hold=total<10000000 or any(r['review'] for r in rows) or manifest['purpose']!='official',
                acceptance='manual review required')

if __name__=='__main__':
    print(json.dumps(report(Path(sys.argv[1])),indent=2))
