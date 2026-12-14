from pathlib import Path
import hashlib,sys
def collect(root):
 return {f.relative_to(root).as_posix():hashlib.sha256(f.read_bytes()).digest() for f in root.rglob('*') if f.is_file() and f.relative_to(root).as_posix() not in ('version.h','delta.h')}
expected,actual=map(collect,map(Path,sys.argv[1:3]))
print('expected',len(expected),'actual',len(actual))
for g in [expected.keys()-actual.keys(),actual.keys()-expected.keys(),{p for p in actual.keys()&expected.keys() if actual[p]!=expected[p]}]:
 print(len(g),list(g)[:8])
assert expected==actual
