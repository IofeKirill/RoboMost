import sys
import unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'runtime'/'zmrobo3d'/'simulator'))
from timed_frames import TimedFrames


class Timing(unittest.TestCase):
    def setUp(self):
        self.ops = []
        self.queue = TimedFrames(lambda *args: self.ops.append(args) or 42)

    def test_exact_time_and_output(self):
        for i in range(200):
            self.assertEqual(self.queue('advance', .001, [], [[1, i]]), [])
        self.queue.flush()
        self.assertEqual(len(self.ops), 13)
        self.assertLessEqual(max(op[1] for op in self.ops), .016000001)
        self.assertAlmostEqual(sum(op[1] for op in self.ops), .2)
        self.assertEqual([frame[1][0][1] for op in self.ops for frame in op[-1]], list(range(200)))

    def test_reads_and_blocking_operations_are_barriers(self):
        for op in [('system_time',),('advance',.001,[['read',1]],[]),('read',1),('advance',.025),('device',),('motor',1,0)]:
            self.queue('advance',.001)
            self.assertEqual(self.queue(*op),42)
            self.assertEqual(self.ops[-1], op)
            self.assertEqual(self.ops[-2][4],[(.001,[])])

    def test_tasks_are_not_batched(self):
        self.queue('advance',.001)
        with patch('threading.active_count',return_value=2):
            self.queue('advance',.002)
        self.assertEqual(self.ops[-1],('advance',.002))
        self.assertEqual(len(self.ops),2)

    def test_failure_does_not_repeat_motion(self):
        def fail(*args):
            self.ops.append(args)
            raise EOFError
        self.queue.wire = fail
        self.queue('advance',.001)
        with self.assertRaises(EOFError):
            self.queue.flush()
        self.queue.flush()
        self.assertEqual(len(self.ops),1)

if __name__ == '__main__':
    unittest.main()
