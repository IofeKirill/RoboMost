import sys,json,unittest,hashlib
from pathlib import Path
from tempfile import TemporaryDirectory
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'scripts/preview'))
from Preview import prepare

class Preview(unittest.TestCase):
    def test_isolated_copy(self):
        with TemporaryDirectory() as temp:
            path=Path(temp)
            app=path/'Робот 1.0.1'
            (app/'runtime').mkdir(parents=True)
            test=path/'Тест 1.0.2'
            kit=path/'pack'
            (kit/'payload/runtime').mkdir(parents=True)
            names={'RoboMost.exe':b'original exe','runtime/test.py':b'old'}
            for key,body in names.items():(app/key).write_bytes(body)
            (app/'my_project').write_bytes(b'personal')
            def digest(bytes_):return hashlib.sha256(bytes_).hexdigest()
            base={k:dict(sha256=digest(b),size=len(b)) for k,b in names.items()}
            changes={'runtime/test.py':digest(b'new')}
            (kit/'preview.json').write_text(json.dumps(dict(base=base,changes=changes)))
            patch=kit/'payload/runtime/test.py'
            patch.write_bytes(b'corrupt')
            with self.assertRaises(ValueError):prepare(app,kit,test,probe=False)
            self.assertFalse(test.exists())
            patch.write_bytes(b'new')
            self.assertEqual(prepare(app,kit,test,probe=False),test/'RoboMost.exe')
            self.assertFalse((test/'my_project').exists())
            self.assertEqual((test/'runtime/test.py').read_bytes(),b'new')
            self.assertEqual((app/'runtime/test.py').read_bytes(),b'old')
            with self.assertRaises(ValueError):prepare(app,kit,test,probe=False)
if __name__=='__main__':unittest.main()
