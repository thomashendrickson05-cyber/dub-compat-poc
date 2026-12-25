import json,statistics as st,pathlib
d=pathlib.Path(__file__).parent
def rows(f):return [json.loads(x) for x in (d/f).read_text().splitlines()]
a=rows('base.jsonl')
b=rows('new.jsonl')
print('scenario baseline max candidate min/median/max delta additional medians peak max')
for key in dict.fromkeys(x['scenario'] for x in b):
 q=[[r for r in data if r['scenario']==key] for data in (a,b)]
 assert all(len(z)==3 for z in q)
 v,w=[[r['first_engine_mib'] for r in z] for z in q]
 print(key,max(v),min(w),st.median(w),max(w),round(max(v)-max(w),2),*[st.median(r['marginal_engine_mib'] for r in z) for z in q],*[max(r['peak_growth_mib'] for r in z) for z in q])
for k in ('base','new'):
 data=(d/(k+'.audio')).read_text().splitlines()
 print(k,len(data),'frames',sum(int(z.split()[2]) for z in data),'matches',sum(x.endswith('MATCH') for x in data))
for id in (1,2):
 runs=[]
 for label in ('base','new'):
  path=d/f'{label}{id}.json'
  if not path.exists():break
  z=json.loads(path.read_text())
  print(path.name,z['gates'])
  runs.append(z['runs'])
 if len(runs)==2:
  for k in ['avg_us','p99_us']:
   delta=[]
   for x,y in zip(*runs):
    assert all(x[name]==y[name] for name in ('rate','scenario','block'))
    if x[k]>0:delta.append(100*(y[k]/x[k]-1))
    if x['rate']==48000 and x['block']==128:print(k,x['scenario'],x[k],y[k])
   print(k,'median % change',st.median(delta))
if (d/'thread-cost.txt').exists():
 rows=[x.split() for x in (d/'thread-cost.txt').read_text().splitlines()]
 for scenario in dict.fromkeys(r[2] for r in rows):
  vals=[[float(r[3]) for r in rows if r[1]==name and r[2]==scenario] for name in ('base','new')]
  if all(len(v)==6 for v in vals):
   b,c=map(st.median,vals)
   diff=[100*(y/x-1) for x,y in zip(*vals)]
   print(scenario,'thread us medians',b,c,'median paired delta %',st.median(diff),'range',min(diff),max(diff))
