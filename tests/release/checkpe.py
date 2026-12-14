from pathlib import Path
import subprocess,re,sys
def inspect(p):
 return subprocess.check_output(['x86_64-w64-mingw32-objdump','-p',p],text=True,errors='ignore')
def check(p):
 for block in inspect(p).split('DLL Name: ')[1:]:
  d=block.splitlines()[0];lib=Path('WinBase',d)
  if not lib.exists(): continue
  uses=set(re.findall(r'<none>\s+\w+\s+(\S+)',block.split('\n\n')[0]))
  offers=set(re.findall(r'\+base\[\s*\d+\]\s+\w+\s+(\S+)',inspect(lib)))
  print(d,len(uses),len(offers),'missing', len(uses-offers),list(uses-offers)[:2])
  assert uses and not uses-offers
check(sys.argv[1] if len(sys.argv)>1 else 'win/RoboMost.exe')
