"""Local integration test of the actual updater with tiny ad-hoc signed bundles."""
import base64, hashlib, json, os, platform, plistlib, subprocess, sys, tempfile, time
from pathlib import Path
from shutil import copy2
def cmd(*args,**kw):
    return subprocess.check_output(args,**kw).decode().strip()
def bundle(path,version,source):
    contents=path/'Contents'
    (contents/'MacOS').mkdir(parents=True)
    (contents/'Resources').mkdir()
    with (contents/'Info.plist').open('wb') as f:
        plistlib.dump(dict(CFBundleExecutable='RoboMost',CFBundleIdentifier='ru.iofe-school.robomost.test',
            CFBundlePackageType='APPL',CFBundleShortVersionString=version,CFBundleVersion=version),f)
    cmd('clang','-DVER="'+version+'"',source,'-o',contents/'MacOS/RoboMost')
    (contents/'Resources'/'version.txt').write_text(version)
    cmd('codesign','--force','--sign','-',path)
    cmd('codesign','--verify','--deep','--strict',path)
def test():
    assert sys.platform=='darwin'
    helper=(Path(__file__).resolve().parents[1]/'resources/desktop-update.cjs').read_text()
    with tempfile.TemporaryDirectory() as work:
        t=Path(work).resolve()
        app=t/'Test Folder'/'RoboMost.app'
        source=t/'fixture.c'
        source.write_text(r"""#include <string.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv){
    if(argc==2 && !strcmp(argv[1],"--version")){puts("RoboMost " VER);return 0;}
    if(argc==2 && !strcmp(argv[1],"--check-installation"))return 0;
    FILE *f=fopen(getenv("RM_RESULT"),"w");if(!f)return 1;
    fputs(VER,f);fclose(f);return 0;
}""")
        bundle(app,'1.0.0',source)
        bundle(t/'volume/RoboMost.app','1.0.1',source)
        dl=t/'RoboMostUpdate-ABCDEFG'
        dl.mkdir(mode=0o700)
        arch=cmd('node','-p','process.arch')
        assert arch=={'arm64':'arm64','x86_64':'x64'}[platform.machine()]
        dmg=dl/f'RoboMost-1.0.1-macOS-{arch}.dmg'
        cmd('hdiutil','create','-srcfolder',t/'volume','-volname','RoboMost','-format','UDZO',dmg)
        info=dict(schema=1,product='RoboMost',channel='stable',platform='macos-'+arch,version='1.0.1',
                  notes='Fixture',size=dmg.stat().st_size,sha256=hashlib.sha256(dmg.read_bytes()).hexdigest())
        # The ephemeral private key never leaves Node. Only a temporary bundle uses its public pin.
        js="""const c=require('crypto'),{publicKey:p,privateKey:s}=c.generateKeyPairSync('ed25519');
const key=p.export({format:'der',type:'spki'}).subarray(-32);
const payload=Buffer.from(process.argv[1]);
console.log(JSON.stringify({alg:'Ed25519',publicKey:key.toString('base64'),payload:payload.toString('base64'),signature:c.sign(null,payload,s).toString('base64')}));"""
        signed=cmd('node','-e',js,json.dumps(info))
        (dl/'index.json').write_text(signed)
        pin=hashlib.sha256(base64.b64decode(json.loads(signed)['publicKey'])).hexdigest()
        import re
        path=app/'Contents/Resources/resources/desktop-update.cjs'
        path.parent.mkdir()
        path.write_text(re.sub("const pin='[a-f0-9]+'","const pin='"+pin+"'",helper))
        py=app/'Contents/Resources/python/bin/python3'
        py.parent.mkdir(parents=True)
        py.symlink_to(sys.executable)
        # Simulate the former process having already exited.
        result=t/'restarted'
        node=app/'Contents/Helpers/node'
        node.parent.mkdir()
        copy2(cmd('node','-p','process.execPath'),node)
        cmd(node,path,'1.0.0',dl,'2147483601','ru','install',cwd=dl,env=dict(os.environ,RM_RESULT=str(result)),timeout=180)
        for _ in range(60):
            if result.exists():break
            time.sleep(.2)
        assert result.read_text()=='1.0.1','New application did not start'
        assert (app/'Contents/Resources/version.txt').read_text()=='1.0.1'
        cmd('codesign','--verify','--deep','--strict',app)
        assert not dmg.exists()
        print('Native DMG upgrade, signature, atomic exchange and relaunch passed',arch)
if __name__=='__main__':test()
