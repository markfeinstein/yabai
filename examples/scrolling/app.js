(() => {
  'use strict';

  const { createSpaces, project, transitionSpaces } = ScrollingLayout;
  const controls = document.querySelector('#controls');
  const spacePicker = document.querySelector('#space');
  const viewport = document.querySelector('#viewport');
  const overview = document.querySelector('#overview');
  const policy = document.querySelector('#policy');
  const centerSingle = document.querySelector('#center-single');
  const fixedWidthForm = document.querySelector('#fixed-width-form');
  const fixedWidthInput = document.querySelector('#fixed-width');
  const setWidthButton = fixedWidthForm.querySelector('button');
  const widthInput = document.querySelector('#width');
  const heightInput = document.querySelector('#height');
  const widthValue = document.querySelector('#width-value');
  const heightValue = document.querySelector('#height-value');
  const readout = document.querySelector('#readout');

  function demoSpaces() {
    return createSpaces([
      { width: 1000, height: 460, columns: [
        { width: 420, windows: ['Terminal'] },
        { width: 520, windows: ['Editor', 'Review'] },
        { width: 360, windows: ['Notes'] },
        { width: 560, windows: ['Browser'] },
      ] },
      { width: 840, height: 380, columns: [
        { width: 360, windows: ['Mail', 'Chat'] },
        { width: 480, windows: ['Calendar'] },
        { width: 420, windows: ['Documents'] },
      ] },
    ]);
  }

  let workspace = demoSpaces();
  let nextWindow = 1;

  function element(tag, className, text) {
    const node = document.createElement(tag);
    node.className = className;
    if (text !== undefined) node.textContent = text;
    return node;
  }

  function span(node, x, width, total) {
    node.style.left = `${100 * x / total}%`;
    node.style.width = `${100 * width / total}%`;
  }

  function windowButton(id, kind) {
    const button = element('button', kind, id);
    button.dataset.window = id;
    button.dataset.focusKey = `${kind}:${id}`;
    button.title = id;
    return button;
  }

  function showColumn(state, frame, index) {
    const left = frame.x - state.offset;
    const right = left + frame.width;
    const start = Math.max(0, left);
    const end = Math.min(state.width, right);
    if (start >= end) return null;

    const column = state.columns[index];
    const focused = index === state.focus;
    const clipped = left < 0 || right > state.width;
    const card = element('div', 'column');
    card.classList.toggle('focused', focused);
    card.classList.toggle('cut-left', left < 0);
    card.classList.toggle('cut-right', right > state.width);
    card.classList.toggle('preview', clipped && !focused);
    span(card, start, end - start, state.width);

    if (column.windows.length > 1 && (focused || !clipped)) {
      const tabs = element('div', 'tabs');
      tabs.setAttribute('role', 'group');
      tabs.setAttribute('aria-label', `Stack in column ${index + 1}`);
      for (const id of column.windows) {
        const tab = windowButton(id, 'tab');
        tab.setAttribute('aria-pressed', id === column.active);
        tabs.append(tab);
      }
      card.append(tabs);
    }
    const body = windowButton(column.active, 'window');
    body.setAttribute('aria-label', `Focus ${column.active} in column ${index + 1}`);
    if (focused) body.setAttribute('aria-current', 'true');
    card.append(body);
    return card;
  }

  function render() {
    const { activeSpace, spaces } = workspace;
    const state = spaces[activeSpace];
    const { columns, ribbonWidth } = project(state);
    const column = state.columns[state.focus];
    const frame = columns[state.focus];
    const tabIndex = column ? column.windows.indexOf(column.active) : -1;
    const focusKey = viewport.contains(document.activeElement) ? document.activeElement.dataset.focusKey : null;

    spacePicker.value = activeSpace;
    widthValue.value = widthInput.value = state.width;
    heightValue.value = heightInput.value = state.height;
    policy.value = state.policy;
    centerSingle.checked = state.centerSingle;
    fixedWidthInput.value = column?.width ?? '';
    fixedWidthInput.disabled = setWidthButton.disabled = !column;
    const noLeft = state.focus <= 0;
    const noRight = state.focus >= state.columns.length - 1;
    const disabled = {
      'focus-column:-1': noLeft,
      'focus-column:1': noRight,
      'focus-tab:-1': tabIndex <= 0,
      'focus-tab:1': !column || tabIndex === column.windows.length - 1,
      'move-column:-1': noLeft,
      'move-column:1': noRight,
      'set-preset': !column,
      'toggle-expand': !column,
      remove: !column,
      'stack:-1': noLeft,
      'stack:1': noRight,
      split: !column || column.windows.length < 2,
    };
    for (const button of controls.querySelectorAll('button[data-action]')) {
      const { action, delta } = button.dataset;
      button.setAttribute('aria-disabled', (disabled[`${action}:${delta}`] ?? disabled[action]) === true);
      if (action === 'toggle-expand') button.setAttribute('aria-pressed', column?.expanded ?? false);
    }

    viewport.style.aspectRatio = `${state.width} / ${state.height}`;
    viewport.style.maxWidth = `${Math.min(state.width, state.width * 560 / state.height)}px`;
    const cards = columns.map((frame, index) => showColumn(state, frame, index)).filter(Boolean);
    viewport.replaceChildren(...(cards.length ? cards : [element('div', 'hint', 'No windows — add a window to start.')]));
    if (focusKey) {
      const buttons = [...viewport.querySelectorAll('[data-focus-key]')];
      const target = buttons.find((button) => button.dataset.focusKey === focusKey && button.dataset.window === column?.active)
        ?? viewport.querySelector('[aria-current]') ?? viewport;
      target.focus({ preventScroll: true });
    }

    const mapStart = Math.min(0, state.offset);
    const mapWidth = Math.max(ribbonWidth, state.offset + state.width) - mapStart;
    const tiles = columns.map(({ x, width }, index) => {
      const tile = element('div', index === state.focus ? 'tile focused' : 'tile');
      span(tile, x - mapStart, width, mapWidth);
      return tile;
    });
    const viewBox = element('div', 'view-box');
    span(viewBox, state.offset - mapStart, state.width, mapWidth);
    overview.replaceChildren(...tiles, viewBox);

    const focused = column ? `${column.active} · column ${state.focus + 1}/${columns.length}`
      + ` · tab ${tabIndex + 1}/${column.windows.length} · ${frame.width} px layout width, ${column.width} px stored`
      : 'No focused window';
    readout.textContent = `Space ${activeSpace + 1} · ${state.width} × ${state.height} px`
      + ` · ribbon ${ribbonWidth} px · offset ${state.offset} px | ${focused}`;
  }

  function run(action) {
    if (action.type === 'reset') {
      workspace = demoSpaces();
      nextWindow = 1;
    } else {
      workspace = transitionSpaces(workspace, action);
    }
    render();
  }

  controls.addEventListener('click', (event) => {
    const button = event.target.closest('button[data-action]');
    if (!button || button.getAttribute('aria-disabled') === 'true') return;
    const { action: type, delta, preset } = button.dataset;
    if (type === 'insert') run({ type, id: `Window ${nextWindow++}` });
    else run({ type, delta: Number(delta), preset });
  });
  spacePicker.addEventListener('change', () => run({ type: 'select-space', index: Number(spacePicker.value) }));
  policy.addEventListener('change', () => run({ type: 'set-policy', policy: policy.value }));
  centerSingle.addEventListener('change', () => run({ type: 'set-center-single', enabled: centerSingle.checked }));
  fixedWidthForm.addEventListener('submit', (event) => {
    event.preventDefault();
    run({ type: 'set-width', width: fixedWidthInput.valueAsNumber });
  });
  for (const input of [widthInput, heightInput]) {
    input.addEventListener('input', () => run({ type: 'resize', width: widthInput.valueAsNumber, height: heightInput.valueAsNumber }));
  }
  viewport.addEventListener('click', (event) => {
    const button = event.target.closest('button[data-window]');
    if (button) run({ type: 'focus-window', id: button.dataset.window });
  });
  viewport.addEventListener('keydown', (event) => {
    if (event.altKey || event.ctrlKey || event.metaKey || event.shiftKey) return;
    const action = {
      ArrowLeft: { type: 'focus-column', delta: -1 },
      ArrowRight: { type: 'focus-column', delta: 1 },
      ArrowUp: { type: 'focus-tab', delta: -1 },
      ArrowDown: { type: 'focus-tab', delta: 1 },
    }[event.key];
    if (action) {
      event.preventDefault();
      run(action);
    }
  });
  render();
})();
