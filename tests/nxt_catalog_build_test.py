#!/usr/bin/env python3
"""Compile every current NXT help example for the physical VM and desktop.

Example: python3 tests/nxt_catalog_build_test.py --nbc /path/to/nbc
 --prepare /path/to/nxc_compiler_tests --cxx g++ --report report.json
Only compiles examples; never contacts or flashes a brick.
"""
import argparse, concurrent.futures, hashlib, json, pathlib, subprocess, tempfile
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--nbc',required=True)
parser.add_argument('--prepare',required=True)
parser.add_argument('--cxx',default='g++')
parser.add_argument('--report',required=True)
parser.add_argument('--jobs',type=int,default=4)
args=parser.parse_args()
root=pathlib.Path(__file__).resolve().parents[1]
items=json.loads((root/'resources/nxt/commands.json').read_text(encoding='utf-8'))
with tempfile.TemporaryDirectory(prefix='robomost-nxt-catalog-') as directory:
    work=pathlib.Path(directory)
    def check(item):
        name=item['id']; folder=work/name; folder.mkdir()
        source=folder/'sample.nxc'; source.write_text(item['example'],encoding='utf-8')
        output=folder/'sample.rxe'
        native=subprocess.run([args.nbc,'-EF','-I='+str(root/'runtime/nxt'),'-O='+str(output),str(source)],capture_output=True,text=True)
        valid=output.is_file() and output.read_bytes().startswith(b'MindstormsNXT')
        prepared=subprocess.run([args.prepare,'--prepare',str(source),str(folder/'desktop')],capture_output=True,text=True)
        desktop=False; diagnostic=prepared.stderr
        if prepared.returncode==0:
            compiled=subprocess.run([args.cxx,'-std=c++17','-pthread','-fsyntax-only',prepared.stdout.strip()],capture_output=True,text=True)
            desktop=compiled.returncode==0; diagnostic=compiled.stderr
        row=dict(command=name,exampleSha256=hashlib.sha256(item['example'].encode()).hexdigest(),nativeRXE=valid,desktopSyntax=desktop)
        if not valid: row['nativeDiagnostic']=native.stdout+native.stderr
        if not desktop: row['desktopDiagnostic']=diagnostic
        return row
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1,args.jobs)) as executor:
        results=list(executor.map(check,items))
pathlib.Path(args.report).write_text(json.dumps(results,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
failures=[row['command'] for row in results if not row['nativeRXE'] or not row['desktopSyntax']]
print(f'{len(results)-len(failures)}/{len(results)} examples passed both targets')
if failures: print('Failures:',', '.join(failures));raise SystemExit(1)
