"""Opt-in, read-only workspace state stream over yabai's existing IPC."""
import argparse
import json
import queue
import subprocess
import sys
import threading
import time
from contextlib import contextmanager

import workspace_trace as trace

FIELDS = {'windows': trace.WINDOW_FIELDS, 'spaces': trace.SPACE_FIELDS, 'displays': trace.DISPLAY_FIELDS}


@contextmanager
def subscription(client):
    # Drain the socket while inventory queries run. Overflow invalidates the stream;
    # never block the reader indefinitely or silently discard a topology event.
    pending = queue.Queue(maxsize=4096)
    failed = threading.Event()
    filters = [name for name in trace.EVENT_FIELDS if name != 'snapshot']
    with subprocess.Popen([client, '-m', 'subscribe', *filters], stdout=subprocess.PIPE,
                          stdin=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True) as child:
        def read():
            try:
                for event in trace.events(child.stdout):
                    pending.put_nowait(event['event'])
            except (trace.TraceError, OSError, queue.Full):
                pass
            finally:
                failed.set()
                try:
                    pending.put_nowait(None)
                except queue.Full:
                    pass

        def check():
            if failed.is_set() or child.poll() is not None:
                raise trace.TraceError('lost subscription')

        def receive(timeout):
            check()
            try:
                name = pending.get(timeout=max(0, timeout))
            except queue.Empty:
                return None
            if name is None:
                raise trace.TraceError('lost subscription')
            return name

        reader = threading.Thread(target=read, daemon=True)
        reader.start()
        try:
            if receive(5) != 'snapshot':
                raise trace.TraceError('no initial snapshot')
            yield receive, check
        finally:
            trace.stop_subscription(child)
            reader.join(timeout=2)


def inventory(client, name):
    fields = FIELDS[name]
    result = trace.query(client, ('query', '--' + name, ','.join(fields)), trace.inventory(fields))
    if result['status'] != 'ok':
        raise trace.TraceError('inventory unavailable')
    rows = result['data']
    indexed = {row['id']: row for row in rows}
    if len(indexed) != len(rows) or 0 in indexed:
        raise trace.TraceError('invalid inventory IDs')
    return indexed


def emit(**record):
    print(json.dumps(record, allow_nan=False, separators=(',', ':')), flush=True)


def stream(client, names):
    with subscription(client) as (receive, check):
        previous = {name: inventory(client, name) for name in names}
        revision = 0
        check()
        emit(event='snapshot', revision=revision, state={k: list(v.values()) for k,v in previous.items()})
        while True:
            # Reconcile periodically even when a command does not emit a signal.
            if receive(30):
                deadline = time.monotonic() + .1
                while time.monotonic() < deadline and receive(deadline - time.monotonic()):
                    pass
            changes = {}
            for name, old in previous.items():
                current = inventory(client, name)
                if current != old:
                    changes[name] = {'remove': sorted(old.keys() - current.keys()),
                                     'upsert': [row for key,row in current.items() if old.get(key) != row]}
                    previous[name] = current
            check()
            if changes:
                revision += 1
                emit(event='delta', revision=revision, changes=changes)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--yabai', default='yabai')
    parser.add_argument('--state', default=','.join(FIELDS))
    args = parser.parse_args()
    names = args.state.split(',')
    if len(set(names)) != len(names) or not set(names) <= FIELDS.keys():
        parser.error('choose comma-separated windows,spaces,displays without duplicates')
    try:
        stream(args.yabai, names)
    except KeyboardInterrupt:
        return 0
    except BrokenPipeError:
        return 1
    except (OSError, trace.TraceError):
        emit(event='resync')
        return 1


if __name__ == '__main__':
    sys.exit(main())
