# SPDX-License-Identifier: AGPL-3.0-only
import csv
from pathlib import Path
rows=list(csv.DictReader(Path(__file__).with_name('stability.csv').open()))
assert all(int(r['allocs'])==int(r['frees'])==0 for r in rows)
for phase,expected in [('built',56),('retired',56),('seconds',21),('destroyed',7),('reprepare',9)]:
    values=[r for r in rows if r['phase']==phase]
    assert len(values)==expected
    print(phase,len(values))
    for k in ('rssMiB','allocatedPlusMappedMiB','freeArenaMiB'):
        a=[float(r[k]) for r in values]
        print(k,'min',min(a),'max',max(a),'last',a[-1])
print('Cumulative audio thread allocations and frees both zero')
