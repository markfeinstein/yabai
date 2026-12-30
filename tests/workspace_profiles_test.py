import json
import pathlib
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / 'scripts'))
import workspace_profiles as profiles


PROFILE = {'displays': 2, 'space': 'dev', 'template': 'work', 'settle_ms': 300}


class ProfileTest(unittest.TestCase):
    def test_invalid(self):
        for change in [{'space': 'recent'}, {'space':'--undo'}, {'template':'../work'}, {'settle_ms':True},
                       {'displays':0}, {'launch':'no'}, {'space': '2'}]:
            with self.assertRaises(ValueError):
                profiles.validate([{**PROFILE, **change}])
        with self.assertRaises(ValueError):
            profiles.validate([PROFILE, PROFILE])

    def test_changed_target(self):
        with patch.object(profiles, 'target', side_effect=[10,11]), \
             patch.object(profiles, 'topology', return_value=(1,2)), \
             patch.object(profiles, 'preview', return_value={'applicable': True}), \
             patch.object(profiles, 'apply') as apply:
            with self.assertRaises(profiles.TraceError):
                profiles.restore('client', PROFILE, (1,2), True, lambda _:None)
            apply.assert_not_called()

    def test_watch_ignores_startup_and_duplicate_notifications(self):
        from argparse import Namespace
        from contextlib import nullcontext
        from unittest.mock import Mock
        events = Mock(side_effect=['window_created', 'display_added', 'display_resized', KeyboardInterrupt])
        args = Namespace(yabai='client', watch=True, apply=True, pending=0)
        with patch.object(profiles, 'subscription', return_value=nullcontext((events, None))), \
             patch.object(profiles, 'topology', side_effect=[(1,), (1,2), (1,2), (1,2), (1,2)]), \
             patch.object(profiles, 'stable', return_value=True), patch.object(profiles, 'restore') as restore:
            with self.assertRaises(KeyboardInterrupt):
                profiles.run(args, profiles.validate([PROFILE]))
            restore.assert_called_once_with('client', PROFILE, (1,2), True, events, 0)

    def test_destroyed_space_cancels_arrival_settling(self):
        from unittest.mock import Mock
        events = Mock(side_effect=['window_created', 'space_destroyed', None])
        with patch.object(profiles, 'target', return_value=10), \
             patch.object(profiles, 'preview', side_effect=[{'applicable':False,'missing':[1]}, {'applicable':True}]), \
             patch.object(profiles, 'topology', return_value=(1,2)), patch.object(profiles, 'apply') as apply:
            with self.assertRaises(profiles.TraceError):
                profiles.restore('client', PROFILE, (1,2), True, events, 5)
            apply.assert_not_called()

    def test_busy_workspace(self):
        with patch.object(profiles, 'target', return_value=10), \
             patch.object(profiles, 'topology', return_value=(1,2)), \
             patch.object(profiles, 'preview', return_value={'applicable': True}), \
             patch.object(profiles, 'apply') as apply:
            with self.assertRaises(profiles.TraceError):
                profiles.restore('client', PROFILE, (1,2), True, lambda _: 'mission_control_enter')
            apply.assert_not_called()

    def test_cli(self):
        with tempfile.TemporaryDirectory() as directory:
            tmp = pathlib.Path(directory)
            config = tmp/'profiles.json'
            config.write_text(json.dumps([PROFILE]))
            client = tmp/'yabai'
            client.write_text('''#!/usr/bin/env python3
import pathlib, sys, json, time
args = sys.argv[2:]
if args[0] == 'subscribe':
    print(json.dumps(dict(sequence=0,event='snapshot',window=2,space=10,display=1)), flush=True)
    time.sleep(1)
    print(json.dumps(dict(sequence=1,event='window_created',window=4)), flush=True)
    time.sleep(8)
elif args[:2] == ['query','--displays']:
    print(json.dumps([dict(id=i,frame=dict(x=i*100,y=0,w=100,h=80)) for i in [1,2]]))
elif args[:2] == ['query','--tree']:
    assert args[2:]==['--space','dev']
    print(json.dumps({'sid':10}))
elif args == ['space','dev','--preview-template','work']:
    marker = pathlib.Path('previewed')
    print(json.dumps(dict(applicable=marker.exists(),missing=[] if marker.exists() else [0],extra=[],ambiguous=[])))
    marker.touch()
elif args == ['space','dev','--apply-template','work','--if-sid','10']:
    with open('applied','a') as log: log.write('once')
    print(json.dumps(dict(changed=False)))
else: raise SystemExit(1)
''')
            client.chmod(0o700)
            cmd = [sys.executable, '-B', profiles.__file__, config, '--yabai', client]
            def run(*args):
                return subprocess.run([*cmd,*args], cwd=tmp, text=True, capture_output=True, timeout=8)
            dry = run()
            self.assertIn('missing', dry.stdout)
            self.assertFalse((tmp/'applied').exists())
            (tmp/'previewed').unlink()
            pending = run('--apply','--pending','5')
            self.assertEqual(pending.returncode,0,pending.stderr)
            self.assertEqual((tmp/'applied').read_text(),'once')
            self.assertEqual(json.loads(pending.stdout.splitlines()[-1]), {'unchanged':'work','sid':10})


if __name__ == '__main__':
    unittest.main()
