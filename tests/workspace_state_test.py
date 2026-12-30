import json
import pathlib
import subprocess
import sys
import tempfile
import unittest

SCRIPT = pathlib.Path(__file__).resolve().parents[1] / 'scripts/workspace_state.py'


class StreamTest(unittest.TestCase):
    def test_disconnect_during_query(self):
        with tempfile.TemporaryDirectory() as tmp:
            client = pathlib.Path(tmp) / 'client'
            client.write_text('''#!/usr/bin/env python3
import json, pathlib, sys, time
marker = pathlib.Path(__file__).with_name('query')
if sys.argv[2] == 'subscribe':
    print(json.dumps(dict(sequence=0,event='snapshot',window=1,space=3,display=4)), flush=True)
    for _ in range(100):
        if marker.exists(): break
        time.sleep(.01)
else:
    marker.touch()
    time.sleep(.3)
    print('[{"id":1}]')
''')
            client.chmod(0o700)
            run = subprocess.run([sys.executable, SCRIPT, '--yabai', client, '--state', 'windows'],
                                 timeout=6, text=True, capture_output=True)
            self.assertEqual(run.returncode, 1)
            self.assertEqual(run.stdout.splitlines(), ['{"event":"resync"}'])

    def test_cli(self):
        with tempfile.TemporaryDirectory() as tmp:
            client = pathlib.Path(tmp) / 'client'
            client.write_text('''#!/usr/bin/env python3
import json, pathlib, sys, time
counter = pathlib.Path(__file__).with_name('count')
if sys.argv[2] == 'subscribe':
    print(json.dumps(dict(sequence=0,event='snapshot',window=1,space=3,display=4)), flush=True)
    for seq in range(1, 10):
        print(json.dumps(dict(sequence=seq,event='window_moved',window=1)), flush=True)
    time.sleep(.7)
    print(json.dumps(dict(sequence=11,event='window_moved',window=1)), flush=True)
else:
    assert sys.argv[2:4] == ['query', '--windows']
    n = int(counter.read_text()) if counter.exists() else 0
    counter.write_text(str(n+1))
    print(json.dumps([dict(id=1,space=n+1,title='private'),dict(id=n+2)]))
''')
            client.chmod(0o700)
            run = subprocess.run([sys.executable, SCRIPT, '--yabai', client, '--state', 'windows'],
                                 timeout=6, text=True, capture_output=True)
            self.assertNotEqual(run.returncode, 0)
            self.assertIn('resync', run.stdout)
            self.assertNotIn('private', run.stdout)
            initial, delta, error = map(json.loads, run.stdout.splitlines())
            self.assertEqual(initial['state']['windows'], [{'id':1,'space':1},{'id':2}])
            self.assertEqual(delta['revision'], 1)
            self.assertEqual(delta['changes']['windows'], {'remove':[2],'upsert':[{'id':1,'space':2},{'id':3}]})
            self.assertEqual(error['event'], 'resync')


if __name__ == '__main__':
    unittest.main()
