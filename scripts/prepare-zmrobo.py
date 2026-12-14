"""Prepare the ABI-specific ZMROBO libraries once, using GNU Arm Embedded 10.3.
Run with the path to the Robots directory of RoboExp 6.1.0. No IDE is needed at run time.
"""
from pathlib import Path
import re,subprocess,sys,json,shutil
r=Path(__file__).resolve().parents[1]/'runtime/zmrobo/e6c'
d=Path(sys.argv[1]).resolve()
import tempfile
scratch=tempfile.TemporaryDirectory()
catalog=json.loads((r.parents[2]/'resources/zmrobo/e6-c/commands.json').read_bytes())
for t,s in [('E6',r/'sdk'),('E7',d/'E7RCU/include'),('M6',d/'M6RCU/Include')]:
 dest=Path(scratch.name,t)
 dest.mkdir(exist_ok=True)
 for f in s.glob('*'):
  if f.suffix.lower() not in ['.h','.c']:continue
  if t=='E6' and f.name=='zmrobo.h':continue
  (dest/f.name).write_bytes(f.read_bytes())
 files={f.name.lower():f.name for f in dest.iterdir()}
 for f in dest.glob('*'):
  if f.suffix.lower() not in ['.h','.c']:continue
  def realname(m):return m[1]+files.get(m[2].decode().lower(),m[2].decode()).encode()+m[3]
  f.write_bytes(re.sub(rb'(^\s*#\s*include\s*[<"])([\w.]+)([>"])',realname,f.read_bytes(),flags=re.M))
 j=dest/files['jmlib.c']
 a=j.read_bytes().decode('gb18030',errors='replace')
 macros=sorted(set(re.findall(r'^\s*#\s*ifdef\s+(_[A-Z_0-9]+_)',a,re.M)))
 print(t,len(macros),macros[:5])
 (dest/'ALL').write_text('\n'.join(macros))
 text='#define _TASK_1_ 1\n#define _MAIN_TASK_DISABLE_\n'+'\n'.join('#define '+m+' 1' for m in macros if m!='_SETWIFIVOICESTRING_' and (t!='M6' or m!='_GETLASERDIST_') and not any(k in m for k in ('_SETLCDPICTURE_', '_GETIR_', 'EXTBLUETOOTH', '_EXISTS','_TASK_','_DEBUG','_HARDWARE')))+'\n#include "'+j.name+'"\n'
 # The E6 servo and angle commands share a guard. The other SDKs use SetMotor(port,0).
 if t=='E6':
  text+='void SetMotorAngle(uint8_t port,int speed,uint32_t angle){SetMotorServo(port,speed,angle);}\n'
 else:
  text+='void SetMotorStop(uint8_t port){SetMotor(port,0);}\n'
 (dest/'lib.c').write_text(text)
 flags=['-mcpu=cortex-m7','-mfpu=fpv5-d16'] if t=='E7' else ['-mcpu=cortex-m4','-mfpu=fpv4-sp-d16']
 flags+=['-mthumb','-mfloat-abi=hard']
 args=flags+['-I.','-Os','-fcommon','-std=gnu99','-fsigned-char','-fgnu89-inline','-ffunction-sections','-fdata-sections','-w','-c','lib.c','-o','lib.o']
 subprocess.run(['arm-none-eabi-gcc',*args],cwd=dest,check=True)
 def run(cmd):
  subprocess.run(cmd,cwd=dest,check=True)
 objs=[str(f.resolve()) for f in (s/'o').glob('*.o') if f.name.lower() not in ('main.o','jmlib.o')]
 if t=='E7':objs=[f for f in objs if Path(f).name not in ('sdmmc_sdcard.o','stm32_it.o','usbd_storage.o','ffunicode.o','ffsystem.o')]
 run(['arm-none-eabi-ld','-r','lib.o',*sorted(objs),'-o','board.o'])
 run(['arm-none-eabi-objcopy','--strip-debug','board.o'])
 shutil.copy(s/'o'/('STM32H743ZITX_FLASH.ld' if t=='E7' else 'STM32F407VGTx_FLASH.ld'),dest/'app.ld')
 run(['arm-none-eabi-gcc',*flags,'-w','-I.','-E','-P','lib.c','-o','lib.i'])
 d=dest
 a=(d/'lib.i').read_text(errors='replace')
 syms=set(re.findall(r' T (\w+)',subprocess.check_output(['arm-none-eabi-nm',d/'lib.o']).decode()))
 keys=(d/'ALL').read_text().splitlines()
 matches={name:(re.sub('volatile ','',ret).strip(),re.sub(r'\s+',' ',params.strip())) for ret,name,params in re.findall(r'^[ \t]*([a-zA-Z0-9_* \t]+?[\s*])([A-Z]\w+)\s*\(([^(){};]*)\)\s*\{',a,re.M) if name in syms}
 found={n:v for n,v in matches.items() if '_'+n.upper()+'_' in keys or n in [e['name'] for e in catalog]}
 out=r/'boards'/t
 out.mkdir(parents=True,exist_ok=True)
 found['SetMotorStop']=('void','uint8_t port')
 found['SetMotorAngle' if t=='E6' else 'SetMotorServo']=('void','uint8_t port, int speed, uint32_t angle')
 # Check every advertised entry has a resolved implementation. Split large groups to fit flash.
 (d/'check.c').write_text('void task1(void){}')
 def check(names):
  link=['arm-none-eabi-gcc',*flags,'check.c','--specs=nano.specs','-T','app.ld','-Wl,--gc-sections',
        *['-Wl,-u,'+n for n in names],'board.o','-lc','-lm','-lnosys','-o','check.elf']
  try:subprocess.run(link,cwd=d,capture_output=True,check=True)
  except subprocess.CalledProcessError:
   if len(names)==1:
    print('Omitting unresolved function',t,names[0])
    del found[names[0]]
   else:
    check(names[:len(names)//2])
    check(names[len(names)//2:])
 check(sorted(found))
 header=['#pragma once','#include <stdint.h>','#include <stddef.h>','#include <stdbool.h>']
 for bits in (8,16,32,64):
  header.extend([f'typedef uint{bits}_t u{bits};', f'typedef int{bits}_t s{bits};'])
 header.extend(['#ifdef __cplusplus','extern "C" {','#endif','void task1(void);'])
 entries=[]
 for n,(ret,params) in sorted(found.items()):
  header.append(f'{ret} {n}({params or "void"});')
  entries.append(dict(name=n,returnType=ret,parameters=params,dependencies=[]))
 header.extend(['#ifdef __cplusplus','}','#endif',''])
 (out/'zmrobo.h').write_text('\n'.join(header),encoding='utf-8')
 (out/'commands.json').write_text(json.dumps(entries,indent=2),encoding='utf-8')
 for name in ('app.ld','board.o'):shutil.copyfile(d/name,out/name)
 for lang in ('c','c++'):
  subprocess.run(['arm-none-eabi-gcc',*flags,'-x',lang,'-fsyntax-only','zmrobo.h'],cwd=out,check=True)
 print(t,len(entries))
