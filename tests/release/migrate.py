from pathlib import Path
import subprocess,os,tempfile
if not __import__('sys').platform.startswith("linux"):
 raise SystemExit("Run only on Linux using the isolated XDG profile.")
exe=Path(os.environ.get('TEST_EXE','lin/RoboMost')).absolute()
with tempfile.TemporaryDirectory() as work:
 base=Path(work);docs=base/'Documents';cfg=base/'.config/RoboStudio';local=base/'.local/share/RoboStudio'
 env={**os.environ,'HOME':str(base),'XDG_CONFIG_HOME':str(cfg.parent),'XDG_DATA_HOME':str(base/'.local/share'),'XDG_CACHE_HOME':str(base/'.cache')}
 cfg.mkdir(parents=True)
 (cfg.parent/'user-dirs.dirs').write_text('XDG_DOCUMENTS_DIR="$HOME/Documents"\n')
 def write(f,txt):
  f.parent.mkdir(parents=True,exist_ok=True)
  f.write_text(txt)
 now=docs/'RoboMost';old=docs/'RoboMost Alpha';beta=docs/'RoboMost Beta'
 write(now/'Авто/Авто.robomost','new');write(old/'Авто/Авто.robomost','old');write(old/'Авто/экран.py','код')
 write(old/'Полигоны/Трасса.xml','alpha');write(beta/'Полигоны/Трасса.xml','beta')
 write(beta/'Урок.py','e7');write(local/'RoboMostAlpha/drafts/a.py','draft')
 write(cfg/'RoboMostAlpha.conf',f'[ui]\nlanguage=be\n[projects]\nrecent={old}/Авто/Авто.robomost\n')
 def go():
  p=subprocess.run([exe,'--migrate-profile'],env=env,capture_output=True,timeout=10)
  assert not p.returncode,(p.returncode,p.stderr)
 go()
 assert not old.exists() and not beta.exists()
 assert (now/'Авто/Авто.robomost').read_text()=='new' and (now/'Import-1/Авто/Авто.robomost').read_text()=='old'
 assert (now/'Import-1/Авто/экран.py').read_text()=='код'
 assert set(p.read_text() for p in (now/'Полигоны').glob('*'))=={'alpha','beta'}
 assert (local/'RoboMost/drafts/a.py').read_text()=='draft'
 a=(cfg/'RoboMost.conf').read_text()
 assert 'language=be' in a and 'Import-1/Авто/Авто.robomost' in a,a
 before={p:p.read_bytes() for p in base.rglob('*') if p.is_file()}
 go()
 assert before=={p:p.read_bytes() for p in base.rglob('*') if p.is_file()}
 print('migration/merge/settings/second run OK')
