# SPDX-License-Identifier: AGPL-3.0-only
"""Copy verified tracked inputs to a new workspace, outside the repository."""
import hashlib,json,subprocess as sp,sys
from pathlib import Path

def git(*cmd):
    return sp.check_output(['git',*cmd]).decode().strip()

def digest(f):
    return hashlib.sha256(f.read_bytes()).hexdigest()

def stage(out, revision):
    if git('rev-parse','HEAD')!=revision or git('status','--porcelain') or Path.cwd().resolve() in out.resolve().parents:
        raise ValueError('expected clean, exact checkout and external destination')
    out.mkdir()
    records={}
    for src,dst in [('tests/fuzz/corpus/fuzz_preset','preset'),('tests/fixtures','fixtures'),
                    ('tests/fuzz/regressions/fuzz_preset','regressions'),('tests/fuzz/preset.dict','preset.dict')]:
        files=git('ls-files','--',src).splitlines()
        if not files:raise ValueError(src)
        for name in files:
            f=Path(name)
            if not f.is_file() or f.is_symlink():raise ValueError(name)
            target=out/dst/f.relative_to(src)
            target.parent.mkdir(exist_ok=True,parents=True)
            target.write_bytes(f.read_bytes())
            if dst!='preset':target.chmod(0o444)
            if digest(target)!=digest(f):raise ValueError(name)
            records[str(target.relative_to(out))]=digest(target)
        print(dst,len(files))
    (out/'inputs.json').write_text(json.dumps(records,sort_keys=True,indent=2)+'\n')
    print(revision,digest(out/'inputs.json'))
if __name__=='__main__':
    stage(Path(sys.argv[1]),sys.argv[2])
