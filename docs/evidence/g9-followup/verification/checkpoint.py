# SPDX-License-Identifier: AGPL-3.0-only
"""Archive a stopped session. No target execution. Original files stay untouched."""
import argparse,hashlib,json,os,shutil,tempfile
from pathlib import Path
from ledger import inspect

def sha(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f,'sha256').hexdigest()

def checkpoint(root,work,number,status,exit_code):
    identity=json.loads((root/'campaign.json').read_text())
    destination=root/f'session-{number:04d}'
    if destination.exists() or number<=0:raise ValueError('invalid or duplicate checkpoint')
    for d in ('preset','artifacts'):
        if not (work/d).is_dir():raise ValueError('missing corpus or artifact folder')
    if root.resolve().is_relative_to(work.resolve()):raise ValueError('use a separate archive root')
    if any(f.is_symlink() for f in work.rglob('*')):raise ValueError('unexpected symlink')
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        dest=Path(tmp)/'staging'
        dest.mkdir()
        for name in ('preset','artifacts'):shutil.copytree(work/name,dest/name)
        shutil.copyfile(work/'run.log',dest/'run.log')
        files={str(f.relative_to(dest)):sha(f) for f in dest.rglob('*') if f.is_file()}
        for name,h in files.items():
            if sha(work/name)!=h:raise ValueError('run changed while copying')
        last,flags=inspect((dest/'run.log').read_bytes())
        data=dict(campaign=identity,status=status,exit=exit_code,log_sha256=files['run.log'],
                  files=files,last=last,flags=flags)
        (dest/'session.json').write_text(json.dumps(data,indent=2,sort_keys=True)+'\n')
        os.rename(dest,destination)
        print(destination.name,last,flags)
if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('root',type=Path)
    p.add_argument('work',type=Path)
    p.add_argument('number',type=int)
    p.add_argument('status',choices=['clean','interrupted-reviewed','hold'])
    p.add_argument('exit_code',type=int)
    a=p.parse_args()
    checkpoint(a.root,a.work,a.number,a.status,a.exit_code)
