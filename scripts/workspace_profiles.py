"""Preview or opt in to strict template recovery on display changes."""
import argparse
import json
import pathlib
import re
import subprocess
import sys
import time

from workspace_state import inventory, subscription
from workspace_trace import TraceError, query, uint64

TOPOLOGY = {'display_added', 'display_removed', 'display_moved', 'display_resized'}
ARRIVAL = {'window_created', 'window_deminimized'}
CANCEL = TOPOLOGY | {'mission_control_enter', 'space_destroyed', 'dock_did_restart'}


def validate(rows):
    if not isinstance(rows, list) or not 1 <= len(rows) <= 32:
        raise ValueError('expected 1–32 profiles')
    profiles = {}
    for row in rows:
        if not isinstance(row, dict) or not {'displays','space','template'} <= row.keys() <= {
                'displays','space','template','settle_ms'}:
            raise ValueError('invalid profile keys')
        count, label, name = row['displays'], row['space'], row['template']
        delay = row.get('settle_ms', 1500)
        if (type(count) is not int or not 1 <= count <= 32 or count in profiles or
                type(delay) is not int or not 250 <= delay <= 30000 or
                not isinstance(label, str) or not re.fullmatch('[A-Za-z][A-Za-z0-9_-]{0,62}', label) or
                label in {'prev','next','first','last','recent','mouse'} or
                not isinstance(name, str) or not re.fullmatch('[a-zA-Z0-9][a-zA-Z0-9._-]{0,62}', name)):
            raise ValueError('invalid or duplicate profile')
        profiles[count] = dict(row, settle_ms=delay)
    return profiles


def topology(client):
    rows = inventory(client, 'displays')
    if not rows or any(r.get('frame', {}).get('w', 0) <= 0 or r['frame'].get('h', 0) <= 0 for r in rows.values()):
        raise TraceError('incomplete display topology')
    return tuple(sorted((key, tuple(row['frame'][k] for k in 'xywh')) for key,row in rows.items()))


def target(client, profile):
    result = query(client, ('query', '--tree', '--space', profile['space']),
                   lambda tree: uint64(tree.get('sid')) if isinstance(tree, dict) else None)
    if not result.get('data'):
        raise TraceError('cannot resolve labeled Space')
    return result['data']


def preview(client, profile):
    args = ('space', profile['space'], '--preview-template', profile['template'])
    result = query(client, args, lambda value: value if isinstance(value, dict) else None)
    if result['status'] != 'ok' or type(result['data'].get('applicable')) is not bool:
        raise TraceError('template preview unavailable; check daemon version and template')
    return result['data']


def apply(client, profile, sid):
    command = [client, '-m', 'space', profile['space'], '--apply-template', profile['template'], '--if-sid', str(sid)]
    try:
        result = subprocess.run(command, timeout=5, check=True, stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        reply = json.loads(result.stdout)
        if not isinstance(reply, dict) or type(reply.get('changed')) is not bool:
            raise ValueError
    except (ValueError, subprocess.TimeoutExpired, subprocess.CalledProcessError):
        raise TraceError('apply not confirmed; inspect the Space before retrying') from None
    status = 'applied' if reply['changed'] else 'unchanged'
    print(json.dumps({status: profile['template'], 'sid': sid}), flush=True)


def restore(client, profile, expected, write, receive, pending=0):
    sid = target(client, profile)
    deadline = time.monotonic() + pending
    while True:
        plan = preview(client, profile)
        print(json.dumps(plan), flush=True)
        if plan['applicable']:
            if write:
                if topology(client) != expected or target(client, profile) != sid:
                    raise TraceError('display or Space changed before apply')
                if receive(0) is not None:
                    raise TraceError('workspace changed during preflight')
                if pending and time.monotonic() >= deadline:
                    raise TraceError('pending restore expired')
                apply(client, profile, sid)
            return True
        if not pending or not plan.get('missing') or plan.get('ambiguous') or plan.get('extra'):
            return False
        while True:
            event = receive(deadline - time.monotonic())
            if not event or time.monotonic() >= deadline:
                raise TraceError('pending restore expired')
            if event in CANCEL:
                raise TraceError('pending restore cancelled by workspace change')
            if event in ARRIVAL:
                break
        # Let the app finish positioning the new window before recomputing the plan.
        if not stable(receive, profile['settle_ms'], deadline):
            raise TraceError('pending restore interrupted')


def stable(receive, delay, deadline):
    until = time.monotonic() + delay / 1000
    while time.monotonic() < until:
        event = receive(min(until, deadline) - time.monotonic())
        if time.monotonic() >= deadline or event in CANCEL:
            return False
        if event in ARRIVAL:
            until = time.monotonic() + delay / 1000
    return True


def run(args, profiles):
    with subscription(args.yabai) as (receive, _):
        last = topology(args.yabai) if args.watch else None
        while True:
            if args.watch and receive(3600) not in TOPOLOGY:
                continue
            deadline = time.monotonic() + 60
            while True:
                before = topology(args.yabai)
                profile = profiles.get(len(before))
                delay = profile['settle_ms'] if profile else 1500
                if stable(receive, delay, deadline) and topology(args.yabai) == before:
                    break
                if time.monotonic() >= deadline:
                    raise TraceError('displays did not settle')
            if before == last:
                continue
            last = before
            if not profile:
                if args.watch:
                    continue
                raise TraceError('no profile for current display count')
            ready = restore(args.yabai, profile, before, args.apply, receive, args.pending)
            if not args.watch:
                return 0 if ready else 2


def unique(pairs):
    if len(dict(pairs)) != len(pairs):
        raise ValueError('duplicate key')
    return dict(pairs)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('profiles', type=pathlib.Path)
    parser.add_argument('--yabai', default='yabai')
    parser.add_argument('--watch', action='store_true', help='only act on future topology changes')
    parser.add_argument('--apply', action='store_true', help='actually apply compatible templates')
    parser.add_argument('--pending', type=int, default=0, help='wait for missing windows, in seconds (max 600)')
    args = parser.parse_args()
    if not 0 <= args.pending <= 600:
        parser.error('pending must be 0–600 seconds')
    try:
        profiles = validate(json.loads(args.profiles.read_text(encoding='utf-8'), object_pairs_hook=unique))
        return run(args, profiles)
    except KeyboardInterrupt:
        return 130
    except (OSError, ValueError, RecursionError, TraceError) as error:
        print('workspace_profiles:', error, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
