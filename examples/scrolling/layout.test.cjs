const { test } = require('node:test');
const assert = require('node:assert/strict');
const { createLayout, createSpaces, project, transition, transitionSpaces } = require('./layout.js');

function sample(columns = [
  { width: 260, windows: ['A'] },
  { width: 320, windows: ['B', 'C'] },
  { width: 240, windows: ['D'] },
]) {
  return createLayout({ width: 600, height: 400, columns });
}

const act = (state, type, args) => transition(state, { type, ...args });
const focus = (state, id) => act(state, 'focus-window', { id });
const resize = (state, width, height = state.height) => act(state, 'resize', { width, height });
const storedWidths = (state) => state.columns.map((column) => column.width);

function frames(state) {
  return project(state).columns.map(({ x, width, height }) => [x, width, height]);
}

test('project places independent widths on one ribbon with a gap', () => {
  const state = sample();
  assert.deepEqual(frames(state), [[0, 260, 400], [276, 320, 400], [612, 240, 400]]);
  assert.equal(project(state).ribbonWidth, 852);
});

test('focus-window reveals with the smallest scroll and clamps to the ribbon', () => {
  let state = sample();
  state = focus(state, 'B');
  assert.equal(state.offset, 0);
  state = focus(state, 'D');
  assert.equal(state.offset, 252);
  state = focus(state, 'C');
  assert.equal(state.offset, 252);
  state = focus(state, 'A');
  assert.equal(state.offset, 0);
});

test('reveal aligns the leading edge of an overwide focused column', () => {
  const state = focus(sample([
    { width: 260, windows: ['A'] },
    { width: 800, windows: ['B'] },
  ]), 'B');
  assert.equal(state.offset, 276);
  assert.deepEqual(frames(state)[1], [276, 800, 400]);
});

test('center policy centers even the end columns and responds to display resize', () => {
  let state = act(sample(), 'set-policy', { policy: 'center' });
  assert.equal(state.offset, -170);
  state = focus(state, 'D');
  assert.equal(state.offset, 432);
  state = resize(state, 400, 500);
  assert.equal(state.offset, 532);
  assert.deepEqual(frames(state)[2], [612, 240, 500]);
  state = act(state, 'set-policy', { policy: 'reveal' });
  assert.equal(state.offset, 452);
});

test('center-on-overflow compares the previous and focused columns, including gaps', () => {
  let state = act(sample(), 'set-policy', { policy: 'center-on-overflow' });
  assert.equal(state.offset, 0); // No previous column yet.
  state = focus(state, 'B');
  assert.equal(state.offset, 0); // A and B fit, although the ribbon overflows.
  state = resize(state, 595);
  assert.equal(state.offset, 138.5); // A and B only overflow by one pixel.
  state = focus(state, 'C');
  assert.equal(state.offset, 138.5); // Switching tabs keeps the same column pair.
  state = resize(state, 596);
  assert.equal(state.offset, 138.5); // Exact fit uses Reveal, keeping the visible column in place.
  state = focus(state, 'D');
  assert.equal(state.offset, 256); // B and D fit, so only reveal D.
  state = focus(state, 'A');
  assert.equal(state.offset, -168); // The first and last columns cannot fit together.
});

test('center-on-overflow remembers the preceding column across policy changes', () => {
  let state = focus(sample(), 'D');
  state = act(state, 'set-policy', { policy: 'center-on-overflow' });
  assert.equal(state.offset, 432);
  state = resize(state, 900);
  assert.equal(state.offset, 0);
});

test('single centering uses the stored width unless Fit is active', () => {
  let state = act(sample([{ width: 260, windows: ['A'] }]), 'set-center-single', { enabled: true });
  assert.deepEqual(frames(state), [[0, 260, 400]]);
  assert.equal(state.offset, -170);
  state = resize(state, 200);
  assert.equal(state.offset, 30);
  state = act(state, 'toggle-expand');
  assert.deepEqual(frames(state), [[0, 200, 400]]);
  assert.equal(state.offset, 0);
  state = act(state, 'toggle-expand');
  state = resize(state, 600);
  state = act(state, 'insert', { id: 'B' });
  assert.equal(state.offset, 0);
  state = act(state, 'remove');
  assert.equal(state.offset, -170);
  state = act(state, 'set-center-single', { enabled: false });
  assert.deepEqual(frames(state), [[0, 600, 400]]);
  assert.equal(state.offset, 0);
});

test('set-width stores exact pixels, exits Fit, and ignores invalid widths', () => {
  let state = act(focus(sample(), 'C'), 'toggle-expand');
  const fitted = state;
  state = act(state, 'set-width', { width: 713 });
  assert.deepEqual(storedWidths(state), [260, 713, 240]);
  assert.equal(state.columns[state.focus].expanded, false);
  assert.equal(fitted.columns[fitted.focus].expanded, true);
  assert.equal(state.columns[state.focus].active, 'C');
  state = resize(state, 350);
  assert.deepEqual(frames(state)[1], [276, 713, 400]);
  assert.equal(state.offset, 276);
  for (const width of [0, -1, 12.5, Infinity, NaN, '90', 65536, Number.MAX_SAFE_INTEGER, Number.MAX_SAFE_INTEGER + 1]) {
    assert.equal(act(state, 'set-width', { width }), state);
  }
});

test('set-preset stores a pixel width once; resize does not recompute it', () => {
  let state = act(focus(sample(), 'C'), 'set-preset', { preset: 'two-thirds' });
  assert.deepEqual(storedWidths(state), [260, 400, 240]);
  assert.equal(state.offset, 76);
  state = resize(state, 360, 320);
  assert.deepEqual(storedWidths(state), [260, 400, 240]);
  assert.deepEqual(frames(state)[1], [276, 400, 320]);
  assert.equal(state.offset, 276);
  state = resize(state, 1000, 300);
  assert.equal(state.offset, 0);
  assert.equal(state.columns[state.focus].active, 'C');
});

test('set-preset rounds to pixels without changing the prior layout', () => {
  const initial = resize(sample(), 500);
  const updated = act(initial, 'set-preset', { preset: 'third' });
  assert.deepEqual(storedWidths(initial), [260, 320, 240]);
  assert.deepEqual(storedWidths(updated), [167, 320, 240]);
});

test('the only column fills extra display width without changing its stored width', () => {
  let state = sample([{ width: 260, windows: ['A'] }]);
  assert.deepEqual(frames(state), [[0, 600, 400]]);
  state = resize(state, 480);
  assert.deepEqual(frames(state), [[0, 480, 400]]);
  state = act(state, 'insert', { id: 'B' });
  assert.deepEqual(storedWidths(state), [260, 240]);
  assert.deepEqual(frames(state), [[0, 260, 400], [276, 240, 400]]);
  state = act(state, 'remove');
  assert.deepEqual(frames(state), [[0, 480, 400]]);
  assert.deepEqual(storedWidths(state), [260]);
  assert.deepEqual(frames(resize(state, 200)), [[0, 260, 400]]);
});

test('toggle-expand fits at most one column and restores its remembered width', () => {
  let state = act(focus(sample(), 'C'), 'toggle-expand');
  assert.deepEqual(frames(state).map((frame) => frame[1]), [260, 600, 240]);
  assert.equal(state.offset, 276);
  state = resize(state, 500);
  assert.deepEqual(frames(state).map((frame) => frame[1]), [260, 500, 240]);
  state = act(focus(state, 'D'), 'toggle-expand');
  assert.deepEqual(frames(state).map((frame) => frame[1]), [260, 320, 500]);
  state = act(state, 'toggle-expand');
  assert.deepEqual(frames(state).map((frame) => frame[1]), [260, 320, 240]);
  state = act(state, 'toggle-expand');
  state = act(state, 'set-preset', { preset: 'half' });
  assert.deepEqual(frames(state).map((frame) => frame[1]), [260, 320, 250]);
});

test('focus-column returns to each stack’s active window without wrapping', () => {
  let state = act(sample(), 'focus-column', { delta: -1 });
  assert.equal(state.focus, 0);
  state = act(state, 'focus-column', { delta: 1 });
  assert.equal(state.columns[state.focus].active, 'B');
  state = act(state, 'focus-tab', { delta: 1 });
  assert.equal(state.columns[state.focus].active, 'C');
  state = act(state, 'focus-tab', { delta: 1 });
  assert.equal(state.columns[state.focus].active, 'C');
  state = act(state, 'focus-column', { delta: 1 });
  state = act(state, 'focus-column', { delta: 1 });
  assert.equal(state.columns[state.focus].active, 'D');
  state = act(state, 'focus-column', { delta: -1 });
  assert.equal(state.columns[state.focus].active, 'C');
});

test('move-column swaps the whole focused column without losing width, Fit, or the active tab', () => {
  const original = act(focus(sample(), 'C'), 'toggle-expand');
  let state = act(original, 'move-column', { delta: -1 });
  assert.deepEqual(state.columns.map(({ windows }) => windows), [['B', 'C'], ['A'], ['D']]);
  assert.equal(state.columns[state.focus], original.columns[1]);
  assert.equal(state.columns[state.focus].active, 'C');
  assert.deepEqual(storedWidths(state), [320, 260, 240]);
  assert.deepEqual(frames(state)[0], [0, 600, 400]);
  assert.equal(state.offset, 0);
  assert.equal(act(state, 'move-column', { delta: -1 }), state);
  state = act(act(state, 'move-column', { delta: 1 }), 'move-column', { delta: 1 });
  assert.deepEqual(state.columns.map(({ windows }) => windows), [['A'], ['D'], ['B', 'C']]);
  assert.equal(state.columns[state.focus], original.columns[1]);
  assert.equal(state.offset, 532);
  assert.equal(act(state, 'move-column', { delta: 1 }), state);
  assert.deepEqual(storedWidths(original), [260, 320, 240]);
});

test('move-column recomputes center-on-overflow using the same pair after reordering', () => {
  const centered = focus(act(sample(), 'set-policy', { policy: 'center-on-overflow' }), 'D');
  assert.equal(centered.offset, 432);
  const moved = act(centered, 'move-column', { delta: -1 });
  assert.equal(moved.columns[moved.focus].active, 'D');
  assert.equal(moved.offset, 252);
});

test('stack left and split right move just the active tab; existing widths survive', () => {
  let state = act(focus(sample(), 'C'), 'stack', { delta: -1 });
  assert.deepEqual(state.columns.map(({ windows }) => windows), [['A', 'C'], ['B'], ['D']]);
  assert.equal(state.columns[state.focus].active, 'C');
  assert.deepEqual(storedWidths(state), [260, 320, 240]);
  state = act(state, 'split', { delta: 1 });
  assert.deepEqual(state.columns.map(({ windows }) => windows), [['A'], ['C'], ['B'], ['D']]);
  assert.equal(state.columns[state.focus].active, 'C');
  assert.deepEqual(storedWidths(state), [260, 260, 320, 240]);
  state = act(state, 'stack', { delta: -1 });
  assert.deepEqual(storedWidths(state), [260, 320, 240]);
  state = act(state, 'remove');
  assert.equal(state.columns[state.focus].active, 'A');
  assert.deepEqual(storedWidths(state), [260, 320, 240]);
});

test('stack right and split left preserve destination width and follow the active tab', () => {
  const original = act(focus(sample(), 'D'), 'toggle-expand');
  assert.equal(act(original, 'stack', { delta: 1 }), original);
  assert.equal(act(original, 'split', { delta: -1 }), original);
  let state = act(focus(original, 'C'), 'stack', { delta: 1 });
  assert.deepEqual(state.columns.map(({ windows }) => windows), [['A'], ['B'], ['D', 'C']]);
  assert.equal(state.focus, 2);
  assert.equal(state.columns[state.focus].active, 'C');
  assert.equal(state.columns[1].active, 'B');
  assert.equal(state.columns[2].expanded, true);
  state = act(state, 'split', { delta: -1 });
  assert.deepEqual(state.columns.map(({ windows }) => windows), [['A'], ['B'], ['C'], ['D']]);
  assert.deepEqual(storedWidths(state), [260, 320, 240, 240]);
  assert.equal(state.focus, 2);
  assert.equal(state.columns[state.focus].active, 'C');
  assert.equal(state.columns[2].expanded, false);
  assert.equal(state.columns[3].expanded, true);
});

test('stack right removes an empty source and adjusts focus to the shifted destination', () => {
  const original = sample();
  assert.equal(act(original, 'stack', { delta: -1 }), original);
  const stacked = act(original, 'stack', { delta: 1 });
  assert.deepEqual(stacked.columns.map(({ windows }) => windows), [['B', 'C', 'A'], ['D']]);
  assert.deepEqual(storedWidths(stacked), [320, 240]);
  assert.equal(stacked.focus, 0);
  assert.equal(stacked.columns[stacked.focus].active, 'A');
});

test('remove picks a neighbor, and empty layouts can be resized and repopulated', () => {
  let state = act(focus(sample(), 'D'), 'remove');
  assert.equal(state.columns[state.focus].active, 'B');
  state = act(state, 'remove');
  assert.equal(state.columns[state.focus].active, 'C');
  state = act(state, 'remove');
  state = act(state, 'remove');
  assert.deepEqual(project(state), { columns: [], ribbonWidth: 0 });
  assert.equal(state.focus, -1);
  assert.equal(state.offset, 0);
  state = act(resize(state, 900), 'insert', { id: 'E' });
  assert.deepEqual(frames(state), [[0, 900, 400]]);
  assert.deepEqual(storedWidths(state), [450]);
  assert.equal(state.columns[state.focus].active, 'E');
});

const actInSpace = (state, type, args) => transitionSpaces(state, { type, ...args });
const selectSpace = (state, index) => actInSpace(state, 'select-space', { index });
const activeLayout = ({ activeSpace, spaces }) => spaces[activeSpace];

function sampleSpaces() {
  return createSpaces([
    { width: 600, height: 400, columns: [
      { width: 260, windows: ['A'] },
      { width: 320, windows: ['B', 'C'] },
    ] },
    { width: 800, height: 500, columns: [{ width: 320, windows: ['X'] }] },
  ]);
}

test('select-space restores each viewport’s dimensions, policy, offset, and window state', () => {
  const initial = sampleSpaces();
  let state = actInSpace(initial, 'set-policy', { policy: 'center' });
  state = actInSpace(state, 'resize', { width: 700, height: 420 });
  state = actInSpace(state, 'focus-window', { id: 'C' });
  state = actInSpace(state, 'set-width', { width: 360 });
  state = actInSpace(state, 'move-column', { delta: -1 });
  const first = activeLayout(state);
  assert.equal(first.offset, -170);
  assert.equal(first.focus, 0);
  assert.equal(first.columns[0].active, 'C');
  assert.equal(first.columns[0].width, 360);
  assert.equal(first.policy, 'center');
  assert.deepEqual([first.width, first.height], [700, 420]);

  state = selectSpace(state, 1);
  assert.equal(activeLayout(state), initial.spaces[1]);
  state = actInSpace(state, 'set-center-single', { enabled: true });
  state = actInSpace(state, 'resize', { width: 900, height: 540 });
  const second = activeLayout(state);
  assert.deepEqual([second.width, second.height], [900, 540]);
  assert.equal(second.offset, -290);
  assert.equal(second.columns[second.focus].active, 'X');
  assert.equal(second.policy, 'reveal');

  state = selectSpace(state, 0);
  assert.equal(activeLayout(state), first);
  assert.equal(first.centerSingle, false);
  assert.equal(activeLayout(selectSpace(state, 1)), second);
  assert.equal(initial.spaces[0].columns[0].active, 'A');
});

test('actions in an empty Space cannot affect another Space, and invalid selections are ignored', () => {
  const initial = selectSpace(sampleSpaces(), 1);
  const empty = actInSpace(initial, 'remove');
  assert.deepEqual(project(activeLayout(empty)), { columns: [], ribbonWidth: 0 });
  assert.equal(activeLayout(empty).offset, 0);
  assert.equal(actInSpace(empty, 'move-column', { delta: -1 }), empty);
  assert.equal(selectSpace(empty, -1), empty);
  assert.equal(selectSpace(empty, 2), empty);
  assert.equal(selectSpace(empty, '0'), empty);
  assert.equal(selectSpace(empty, 1), empty);
  assert.equal(activeLayout(selectSpace(empty, 0)), initial.spaces[0]);
  const repopulated = actInSpace(empty, 'insert', { id: 'Y' });
  assert.equal(activeLayout(repopulated).columns[0].active, 'Y');
  assert.equal(repopulated.spaces[0], initial.spaces[0]);
});
