"""Read-only Ghostty BSP round-trip check. See doc/native_tabs.md."""
import argparse
import json
import subprocess
import time


LAYOUT = ('space', 'display', 'frame', 'split-type', 'split-child', 'stack-index',
          'has-parent-zoom', 'has-fullscreen-zoom')
FIELDS = ','.join(('id', 'pid', 'app', 'has-focus', 'is-visible', 'is-floating') + LAYOUT)


def snapshot(rows):
    tiles = [w for w in rows if w['is-visible'] and not w['is-floating']
             and w['split-child'] in ('first_child', 'second_child')]
    if len(tiles) != 2 or sum(w['has-focus'] for w in tiles) != 1:
        raise ValueError('expected two visible split tiles with one focused')
    active, peer = sorted(tiles, key=lambda w: not w['has-focus'])
    if active['app'] != 'Ghostty' or peer['app'] == 'Ghostty':
        raise ValueError('focus Ghostty beside a different app')
    return active['id'], (active['pid'], peer['pid'], peer['id'],
                          tuple(w[k] for w in (active, peer) for k in LAYOUT))


def check(first, middle, last):
    a, b, c = map(snapshot, (first, middle, last))
    if a[0] == b[0] or a[0] != c[0]:
        raise ValueError('did not observe distinct A → B → A representatives')
    if not a[1] == b[1] == c[1]:
        raise ValueError('process, peer or tile layout changed')


def run():
    print('Start on A. Switch to B after 5 seconds, back to A after 15 seconds.', flush=True)
    samples = []
    start = time.monotonic()
    try:
        for offset in (0, 10, 20):
            time.sleep(max(0, start + offset - time.monotonic()))
            result = subprocess.run(['yabai', '-m', 'query', '--windows', FIELDS, '--space'],
                                    capture_output=True, check=True, timeout=2)
            samples.append(json.loads(result.stdout))
        check(*samples)
    except (KeyError, TypeError, ValueError, OSError, subprocess.SubprocessError) as exc:
        raise SystemExit(f'Ghostty round trip not verified: {exc}') from None
    print('Ghostty and peer kept their sampled layouts through A → B → A')


def self_test():
    a = dict.fromkeys(LAYOUT, 1)
    a.update({'app': 'Ghostty', 'id': 1, 'pid': 10, 'has-focus': True, 'is-visible': True,
              'is-floating': False, 'split-child': 'first_child', 'frame': {'x': 0}})
    peer = dict(a, id=2, app='Editor', **{'has-focus': False, 'split-child': 'second_child'})
    b = dict(a, id=3)
    check([a, peer], [peer, b], [a, peer])
    for middle in ([a, peer], [dict(b, pid=11), peer], [b], [b, dict(peer, id=4)],
                   [dict(b, frame={'x': 10}), peer], [b, dict(peer, frame={'x': 20})],
                   [dict(b, **{'has-parent-zoom': False}), peer]):
        try:
            check([a, peer], middle, [a, peer])
        except ValueError:
            continue
        raise AssertionError('accepted an invalid round trip')
    print('Ghostty snapshot controls passed')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--self-test', action='store_true')
    args = parser.parse_args()
    if args.self_test:
        self_test()
    else:
        run()
