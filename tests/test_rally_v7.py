import sys,json,unittest
from types import SimpleNamespace
from pathlib import Path
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'runtime/zmrobo3d/simulator'))
from course_rules import CourseJudge, validate_spec

class Rally(unittest.TestCase):
    def test_roundtrip(self):
        files=list((root/'resources/fields').glob('rally*.json'))
        self.assertEqual(len(files),40)
        signs=set()
        for f in files:
            course=json.loads(f.read_text(encoding='utf-8'))['courseRules']
            validate_spec(dict(kind='course',course=course))
            judge=CourseJudge.__new__(CourseJudge)
            judge.c=course
            judge.vars={}
            judge.status='running'
            judge.course_clock=None
            judge.body=lambda w:[(w.x+8,w.y),(w.x-8,w.y)]
            judge.route={'r':0}
            x,y=course['coordinateTranslationCm']
            sign=course['sign'];signs.add(sign)
            def tick(t,px,py):
                judge.time=t
                judge.rally('r',SimpleNamespace(x=px,y=py),True)
            tick(0,x-sign*30,y)
            self.assertIsNone(judge.course_clock)
            tick(5,x-sign*7,y)
            self.assertEqual(judge.course_clock,5)
            tick(6,x-sign*30,y);tick(7,x,y)
            self.assertEqual(judge.status,'running')
            for n,(px,py,radius) in enumerate(course['route']):
                tick(8+n,px,py)
            tick(100,x-sign*30,y)
            self.assertEqual(judge.status,'running')
            tick(101,x-sign*7,y)
            self.assertEqual(judge.status,'success')
            self.assertEqual(judge.outcome(0)['time'],96)
        self.assertEqual(signs,{-1,1})
if __name__=='__main__':unittest.main()
