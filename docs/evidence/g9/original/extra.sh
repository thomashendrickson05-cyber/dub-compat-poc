set -eo pipefail
source /workspace/llvm18/activate
cd /workspace/dub-compat-poc
D=/workspace/g9
python3 - <<'PY'
import json
s=json.load(open('tests/fixtures/wavetable_custom.vital'))
a=s['settings']
a['wavetables']=[a['wavetables'][0]]*3
json.dump(s,open('/tmp/g9-three.vital','w'))
PY
"$D/probe" 1 1 /tmp/g9-three.vital >"$D/three.csv"
for i in 0 5; do
 "$D/profile" "$i" 1 2>"$D/$i.sites" >/dev/null
 sort -nr "$D/$i.sites" | awk '{print "0x"$3}' | llvm-addr2line -f -C -e "$D/profile" | sed -n '1~2p' | paste <(sort -nr "$D/$i.sites") - >"$D/$i.alloc"
done
