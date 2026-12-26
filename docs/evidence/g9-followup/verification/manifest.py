# SPDX-License-Identifier: AGPL-3.0-only
"""Record the identity of an existing build. Never starts a campaign."""
import sys,hashlib,json,subprocess as sp
from pathlib import Path
from checkpoint import sha

def git(*cmd):
    return sp.check_output(['git',*cmd]).decode().strip()
def bind(build,inputs,archive,pin):
    if git('status','--porcelain') or git('rev-parse','HEAD')!=pin:
        raise ValueError('dirty or incorrect checkout')
    cache=(build/'CMakeCache.txt').read_text()
    if 'CMAKE_HOME_DIRECTORY:INTERNAL='+str(Path.cwd())+'\n' not in cache:
        raise ValueError('wrong source path')
    commands=sp.check_output(['ninja','-C',build,'-t','commands','fuzz_preset'],text=True)
    flags=['-fsanitize=address,undefined','-fsanitize=fuzzer-no-link','-fno-sanitize-recover=all']
    sources=['common.cpp','synthesis.cpp','preset_reader.cpp','builder.cpp','fuzz_preset.cpp']
    for source in sources:
        if not any(l.endswith('/'+source) and all(f in l for f in flags) for l in commands.splitlines()):
            raise ValueError('check build flags for '+source)
    for f,h in json.loads((inputs/'inputs.json').read_text()).items():
        if sha(inputs/f)!=h:raise ValueError('seed mismatch')
    archive.mkdir()
    record=dict(purpose='verification',revision=pin,tree=git('rev-parse','HEAD^{tree}'),
                target='fuzz_preset',binary_sha256=sha(build/'tests/fuzz_preset'),
                replay_sha256=sha(build/'tests/fuzz_preset_replay'),
                inputs_sha256=sha(inputs/'inputs.json'),commands_sha256=hashlib.sha256(commands.encode()).hexdigest())
    (archive/'campaign.json').write_text(json.dumps(record,indent=2)+'\n')
    (archive/'commands.txt').write_text(commands)
    print('Verified compile flags, seed manifest and executable digests')
if __name__=='__main__':
    bind(*map(Path,sys.argv[1:4]),sys.argv[4])
