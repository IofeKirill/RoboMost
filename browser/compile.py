"""RoboMost Web. Trusted local preview only. Never expose a compiler worker to the Internet."""
from pathlib import Path
import tempfile,os,sys,subprocess,re,shutil,json,ast,concurrent.futures,struct
BASE=Path(__file__).resolve().parent
WIN=os.name=='nt'
ROOT=(BASE/'Compiler') if WIN else Path(os.environ.get('RM_COMPILER',BASE/'Compiler')).resolve()
RT=ROOT/'runtime'
EXE='.exe' if WIN else ''
def run(args,cwd,timeout=60,extra=None):
    env=os.environ.copy()
    for key in ('CPLUS_INCLUDE_PATH','CPATH','C_INCLUDE_PATH','GCC_EXEC_PREFIX','COMPILER_PATH','LIBRARY_PATH','PYTHONPATH','PYTHONHOME','PYTHONSTARTUP','CLANG_CONFIG_FILE_USER_DIR'):
        env.pop(key,None)
    env.pop('ROBOMOST_E6_ARM_BIN',None)
    if WIN:env['PATH']=str(Path(args[0]).parent)+os.pathsep+env.get('PATH','')
    if extra:env.update(extra)
    args=list(map(str,args))
    try:
        p=subprocess.run(args,cwd=cwd,stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=timeout,env=env)
    except subprocess.TimeoutExpired:raise ValueError('Превышено время сборки. Попробуйте сократить программу.')
    if p.returncode:
        reason=p.stdout.decode('utf-8','replace').replace(str(cwd),'').replace(str(ROOT),'').strip()
        raise ValueError(reason[:2400] or 'Сборка остановлена. Код '+str(p.returncode))
    return p.stdout

def arm(name):
    if WIN:return ROOT/'toolchains/ev3/bin'/('arm-c4ev3-linux-gnueabi-'+name+'.exe')
    return 'arm-linux-gnueabi-'+name+('-12' if name in ['gcc','g++'] else '')
def arm_compile(src,obj,w):
    cpp=src.suffix=='.cpp'
    vendor=RT/'vendor/c4ev3'
    args=[arm('g++' if cpp else 'gcc'),'-mcpu=arm926ej-s','-mfloat-abi=soft','-Os','-fno-pie','-fno-merge-constants','-DNDEBUG','-DEV3_NO_CONSTRUCTORS=1','-ffunction-sections','-fdata-sections','-fno-strict-aliasing','-fwrapv','-D_GNU_SOURCE=1','-DEV3STUDIO_BRICK=1','-pthread','-std=gnu++17' if cpp else '-std=gnu99']
    if not WIN:
        inc=ROOT/'toolchains/ev3/arm-linux-gnueabi/include'
        args+=['-nostdinc']
        for d in ([inc/'c++/8.1.0',inc/'c++/8.1.0/arm-linux-gnueabi',inc/'c++/8.1.0/backward'] if cpp else [])+[ROOT/'toolchains/ev3/lib/gcc/arm-linux-gnueabi/8.1.0/include',ROOT/'toolchains/ev3/lib/gcc/arm-linux-gnueabi/8.1.0/include-fixed',inc]:
            args+=['-isystem',d]
    for d in ([vendor,vendor/'include',vendor/'API'] if vendor in src.parents else [RT,vendor,vendor/'include',vendor/'API']):args+=['-I',d]
    run([*args,'-c',src,'-o',obj],w)
def ev3lib(w):
    lib=ROOT/'ev3-runtime.a'
    if lib.exists():return lib
    v=RT/'vendor/c4ev3'
    files=[RT/(n+'.cpp') for n in ('runtime','launcher','ev3_backend','screen','screen_api','extra_api','device_config','sensor_api')]
    files+=list((RT/'brick').glob('*.c'))
    files+=sorted(f for d in ['API','contrib'] for f in (v/d).rglob('*.c') if f!=v/'API/ev3.c')
    objs=[w/('r%d.o'%i) for i in range(len(files))]
    with concurrent.futures.ThreadPoolExecutor(3) as pool:
        list(pool.map(lambda p:arm_compile(p[0],p[1],w),zip(files,objs)))
    run([arm('ar'),'rcs','runtime.a',*objs],w)
    os.replace(w/'runtime.a',lib)
    return lib
def ev3(w,lang,source):
    (w/'entry.txt').write_text(source,encoding='utf-8')
    run([ROOT/('ev3vm'+EXE),lang,sys.executable],w)
    bytecode=w/'program.rbf'
    if bytecode.exists():
        a=bytecode.read_bytes()
        if len(a)<29 or a[:4]!=b'LEGO' or int.from_bytes(a[4:8],'little')!=len(a):raise ValueError('Ошибка в файле RBF.')
        return 'rbf',a
    (w/'wrapper.cpp').write_text('#include "ev3.h"\n#define main ev3_user_main\n#include "native.cpp"\n#undef main\n',encoding='utf-8')
    arm_compile(w/'wrapper.cpp',w/'entry.o',w)
    lib=ev3lib(w)
    link=[arm('g++'),'-mcpu=arm926ej-s','-mfloat-abi=soft','-static','-s','-Wl,--gc-sections','-o','program.elf']
    if WIN:
        link+=['-pthread','entry.o','-Wl,--start-group',lib,'-lm','-lrt','-latomic','-Wl,--end-group']
    else:
        d=ROOT/'toolchains/ev3/arm-linux-gnueabi/lib'
        g=ROOT/'toolchains/ev3/lib/gcc/arm-linux-gnueabi/8.1.0'
        link+=['-nostdlib','-no-pie',d/'crt1.o',d/'crti.o',g/'crtbeginT.o','entry.o','-Wl,--start-group',lib,*[d/('lib'+i+'.a') for i in ('stdc++','m','rt','atomic','pthread','c','dl')],g/'libgcc.a',g/'libgcc_eh.a','-Wl,--end-group',g/'crtend.o',d/'crtn.o']
    run(link,w)
    a=(w/'program.elf').read_bytes()
    if a[:6]!=b'\x7fELF\x01\x01' or a[18:20]!=b'\x28\x00':raise ValueError('Сборка не предназначена для EV3.')
    return 'elf',a


def board_avr(w,board,src):
    mcu,macro,variant,limit={'UNO':('atmega328p','UNO','standard',32256),'NANO':('atmega328p','NANO','eightanaloginputs',30720),'MEGA':('atmega2560','MEGA2560','mega',253952)}[board]
    avr=ROOT/'avr'
    sdk=next((avr/'hardware/avr').iterdir())
    bindir=next((avr/'tools/avr-gcc').iterdir())/'bin'
    core=sdk/'cores/arduino'
    includes=[core,sdk/'variants'/variant]
    sources=[]
    for mod in (sdk/'libraries').iterdir():
        folder=mod/'src'
        if folder.is_dir():
            includes.append(folder)
            sources.extend(f for f in folder.rglob('*') if f.suffix in ['.cpp','.c','.S'])
    def tool(n):return bindir/('avr-'+n+EXE)
    def cc(f,o):
        flags=['-std=gnu++11','-fpermissive','-fno-exceptions','-fno-threadsafe-statics'] if f.suffix=='.cpp' else ['-std=gnu11'] if f.suffix=='.c' else ['-x','assembler-with-cpp']
        run([tool('g++' if f.suffix=='.cpp' else 'gcc'),'-mmcu='+mcu,'-DF_CPU=16000000L','-DARDUINO=10819','-DARDUINO_ARCH_AVR','-DARDUINO_AVR_'+macro,'-Os','-ffunction-sections','-fdata-sections',*flags,*['-I'+str(d) for d in includes],'-c',f,'-o',o],w)
    text='#include <Arduino.h>\n'
    # Declarations for ordinary Arduino sketch functions defined after setup/loop.
    stripped=re.sub(r'(?s)/\*.*?\*/|//[^\n]*','',src)
    signatures=re.findall(r'(?m)^((?:static[ \t]+)?(?:void|int|long|unsigned|byte|float|double|bool|char|uint\d+_t|String)[ \t]+\w+[ \t]*\([^{};=\n]*\))[ \t\r\n]*\{',stripped)
    text+=''.join(sig+';\n' for sig in dict.fromkeys(signatures))
    (w/'sketch.cpp').write_text(text+'#line 1 "sketch.ino"\n'+src,encoding='utf-8')
    cc(w/'sketch.cpp',w/'sketch.o')
    lib=ROOT/('avr-'+board+'.a')
    if not lib.exists():
        sources.extend(f for f in core.iterdir() if f.suffix in ['.c','.cpp','.S'])
        objects=[w/('avr%d.o'%i) for i in range(len(sources))]
        with concurrent.futures.ThreadPoolExecutor(3) as pool:
            list(pool.map(lambda p:cc(p[0],p[1]),zip(sources,objects)))
        run([tool('ar'),'rcs','core.a',*objects],w)
        os.replace(w/'core.a',lib)
    run([tool('gcc'),'-mmcu='+mcu,'-Os','-Wl,--gc-sections','sketch.o',lib,'-lm','-o','program.elf'],w)
    run([tool('objcopy'),'-O','binary','-R','.eeprom','program.elf','program.bin'],w)
    data=(w/'program.bin').read_bytes()
    if not 16<=len(data)<=limit:raise ValueError('Размер программы за пределами памяти '+board)
    return 'avr',data

def limited(src,lang):
    if not isinstance(src,str) or not src.strip() or len(src.encode())>262144 or '\0' in src:raise ValueError('Нужна программа до 256 КиБ.')
    if lang not in ('python','basic'):
        normalized=re.sub(r'\\\r?\n','',src)
        normalized=re.sub(r'/\*.*?\*/',' ',normalized,flags=re.S)
        if re.search(r'(?i)\.incbin|%:|\?\?=|__has_include|__asm|(?<!\w)asm\s*[( {]',normalized):raise ValueError('Веб-сборка не поддерживает встроенный ассемблер и произвольное чтение файлов.')
        for line in normalized.splitlines():
            if re.match(r'\s*#\s*(include|import|embed|pragma|download)',line) and not re.fullmatch(r'\s*#\s*include\s*(?:<[a-zA-Z0-9_+.-]+>|"[a-zA-Z0-9_+.-]+")\s*(?://.*)?',line):
                raise ValueError('Разрешены только заголовки библиотек контроллера без пути.')
    return src.lstrip('\ufeff').replace('\r\n','\n')
def make(job):
    b=job.get('controller');lang=job.get('language');slot=job.get('slot',1)
    if type(slot)!=int or not 1<=slot<=8:raise ValueError('Проверь номер ячейки.')
    src=limited(job.get('source'),lang)
    with tempfile.TemporaryDirectory(prefix='build-',dir=ROOT) as folder:
        w=Path(folder)
        if b=='EV3' and lang in ('python','basic','cpp'):return ev3(w,lang,src)
        if b in ('UNO','MEGA','NANO') and lang=='arduino':return board_avr(w,b,src)
        if b=='NXT' and lang=='nxc':
            (w/'program.nxc').write_bytes(src.encode('cp1251',errors='replace'))
            options=['-EF'] if job.get('enhanced') is True else []
            run([RT/'nxt/nbc'/('nbc'+EXE),'program.nxc','-I='+str(RT/'nxt'),'-O=program.rxe','-sm-',*options],w)
            data=(w/'program.rxe').read_bytes()
            if not data.startswith(b'MindstormsNXT'):raise ValueError('Некорректный RXE.')
            return 'rxe',data
        if b in ('E6','M6','E7') and lang in ('cpp','c'):
            f=w/('program.'+lang);f.write_text(src,encoding='utf-8')
            if '#include' not in src and 'task1' not in src:raise ValueError('Нужна задача task1.')
            if not re.search(r'(?m)^\s*#\s*define\s+_TASK_1_\s+1\b',src):raise ValueError('Добавьте #define _TASK_1_ 1 в начале программы.')
            run([sys.executable,'-I','-B',RT/'zmrobo/e6c/builder.py','brick',f,w/'program.bin','--board',b,'--language',lang],w)
            return 'bin',(w/'program.bin').read_bytes()
        if b in ('IQ1','IQ2') and lang=='cpp' and (b=='IQ2' or slot<=4):
            (w/'program.cpp').write_text(src,encoding='utf-8')
            run([sys.executable,'-I','-B',RT/'vex/build.py','--controller',b,'--language','cpp','--sdk',RT/'vex/sdk','--tools',RT/'vex/tools','--slot',slot,'--source',w/'program.cpp','--output',w/'RoboMost.bin'],w)
            return 'vex',(w/'RoboMost.bin').read_bytes()
        if b=='SPIKE' and lang=='mpy':
            if any(not re.fullmatch(r'[A-Za-z_]\w*(?:\.[A-Za-z_]\w*)*',a.name) for n in ast.walk(ast.parse(src)) if isinstance(n,ast.Import) for a in n.names):
                raise ValueError('Некорректный импорт.')
            (w/'main.py').write_text(src,encoding='utf-8')
            compiler=RT/'spike/compiler'/('windows-x64' if WIN else 'linux-x64')/'mpy_cross_v6'/('mpy-cross'+EXE)
            run([compiler,'-s','main.py','-o','main.mpy','main.py'],w)
            data=(w/'main.mpy').read_bytes()
            if not data.startswith(b'M\x06'):raise ValueError('Нужен формат MicroPython 6.')
            return 'mpy',struct.pack('<I',len(data))+b'__main__\0'+data
        raise ValueError('Выберите подходящий режим программы для контроллера.')

