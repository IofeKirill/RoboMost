import sys, json, zipfile, unittest
from pathlib import Path
from tempfile import TemporaryDirectory
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts/ci'))
from release_archives import pack, transfer, names, sha, SUPPORT, PLATFORMS, ROOT

class OfflineDisk:
    def __init__(self):
        self.items={}
        self.folders=set()
    def info(self,path):
        return self.items.get(path)
    def mkdir(self,path):
        assert path.startswith('app:/RoboMost')
        self.folders.add(path)
    def wait(self,path,digest):
        if self.info(path)!=digest:raise ValueError('checksum')
    def put(self,path,src,digest):
        self.items.setdefault(path,sha(src))
        self.wait(path,digest)
    def request(self,method,op,**kw):
        assert (method,op,kw['overwrite'])==('POST','/move','false')
        assert kw['path'] not in self.items
        self.items[kw['path']]=self.items.pop(kw['from'])

class TestDelivery(unittest.TestCase):
    def test_delivery(self):
        v='1.0.2'
        with TemporaryDirectory() as tmp:
            out=Path(tmp)
            kit=out/'kit';kit.mkdir()
            for item in SUPPORT+('private.key',):
                (kit/item).write_text('test-only')
            def meta(name):
                f=kit/name;f.write_bytes(name.encode())
                return dict(name=name,size=f.stat().st_size,sha256=sha(f))
            platforms={key:meta('RoboMost-'+v+'-'+name) for key,name in PLATFORMS.items()}
            cfg=dict(platforms=platforms,notes=sha(kit/'notes.txt'),patch=meta('Windows-'+v+'.zip'))
            (kit/'builds.json').write_text(json.dumps(cfg))
            release,source=names(v)
            with zipfile.ZipFile(out/source,'w') as archive:
                archive.writestr('RoboMost/SOURCE_MANIFEST.json',json.dumps({'version':v}))
            hashes=pack(v,kit,out)
            self.assertEqual(hashes,pack(v,kit,out))
            with zipfile.ZipFile(out/release) as archive:
                self.assertNotIn('private.key',archive.namelist())
                self.assertEqual(len([s for s in archive.namelist() if s.endswith('.dmg')]),2)
                self.assertIn('1-Publish.cmd',archive.namelist())
            disk=OfflineDisk()
            transfer(disk,v,hashes,out)
            src=ROOT+'/incoming/'+v+'/'+source
            corrupt=disk.items.pop(src)
            with self.assertRaises(ValueError):transfer(disk,v,hashes)
            self.assertNotIn(ROOT+'/'+v+'/'+release,disk.items)
            disk.items[src]='0'*64
            with self.assertRaises(ValueError):transfer(disk,v,hashes)
            disk.items[src]=corrupt
            transfer(disk,v,hashes)
            transfer(disk,v,hashes)
            self.assertEqual(disk.items,{ROOT+'/'+v+'/'+f:h for f,h in zip(names(v),hashes)})
            (kit/cfg['patch']['name']).write_text('wrong')
            with self.assertRaises(ValueError):pack(v,kit,out)
            with self.assertRaises(ValueError):names('../test')
if __name__=='__main__':unittest.main()
