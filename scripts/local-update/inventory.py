"""Write a digest-bound module index for the unprivileged cumulative Windows patch."""
import json,sys,hashlib
from pathlib import Path
plan=json.loads(Path(sys.argv[1]).read_bytes())
stage=Path(sys.argv[2])
def encode(v):
    return json.dumps(v,ensure_ascii=False,separators=(',',':'))
rows=plan.pop('files')
plan.pop('packages',None)
assert plan['version']=='1.0.0' and plan['schema']==1 and plan['platform']=='windows-x86_64'
index=stage/'install.tsv'
with index.open('w',encoding='utf8',newline='\n') as f:
    print(encode(plan)[:-1],file=f)
    for row in rows:
        path,mod=row['path'],row['module']
        assert not any(c in path for c in '\n\r\t') and '..' not in path.split('/')
        print(plan['modules'].get(mod,0),plan['requires'].get(mod,0),row['sha256'],path,encode(row),sep='\t',file=f)
with (stage/'version.h').open('a') as f:
    print('#define INDEX_SHA "'+hashlib.sha256(index.read_bytes()).hexdigest()+'"',file=f)
