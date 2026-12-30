((root) => {
  'use strict';

  const GAP = 16;
  const PRESETS = Object.freeze({ third: 1 / 3, half: 1 / 2, 'two-thirds': 2 / 3 });

  function createLayout({ width, height, columns }) {
    return {
      width, height, policy: 'reveal', centerSingle: false, offset: 0,
      focus: columns.length ? 0 : -1, previousFocusId: null, nextColumnId: columns.length,
      columns: columns.map(({ width, windows }, id) => ({
        id, width, windows: [...windows], active: windows[0], expanded: false,
      })),
    };
  }

  function project(state) {
    let x = 0;
    const columns = state.columns.map((column) => {
      const width = column.expanded ? state.width
        : state.columns.length === 1 && !state.centerSingle ? Math.max(column.width, state.width) : column.width;
      const frame = { x, width, height: state.height };
      x += width + GAP;
      return frame;
    });
    return { columns, ribbonWidth: columns.length ? x - GAP : 0 };
  }

  function clamp(value, min, max) {
    return Math.min(Math.max(value, min), max);
  }

  function focusOffset(state) {
    if (state.focus === -1) return 0;
    const { columns, ribbonWidth } = project(state);
    const { x, width } = columns[state.focus];
    const center = x + (width - state.width) / 2;
    if (state.policy === 'center' || (state.centerSingle && columns.length === 1)) return center;
    if (state.policy === 'center-on-overflow') {
      const previous = columns[state.columns.findIndex(({ id }) => id === state.previousFocusId)];
      if (previous) {
        const pairWidth = Math.max(x + width, previous.x + previous.width) - Math.min(x, previous.x);
        if (pairWidth > state.width) return center;
      }
    }

    // Within this interval the column is fully visible. An overwide column has
    // no such interval, so align its leading edge instead.
    const offset = width > state.width ? x : clamp(state.offset, x + width - state.width, x);
    return clamp(offset, 0, Math.max(0, ribbonWidth - state.width));
  }

  function presetWidth(displayWidth, preset) {
    return Math.max(1, Math.round(displayWidth * PRESETS[preset]));
  }

  function singleWindow(id, window, width) {
    return { id, width, windows: [window], active: window, expanded: false };
  }

  function withoutActive(column) {
    const index = column.windows.indexOf(column.active);
    const windows = column.windows.filter((id) => id !== column.active);
    return { ...column, windows, active: windows[Math.min(index, windows.length - 1)] };
  }

  function transition(state, action) {
    const { focus } = state;
    const columns = [...state.columns];
    const column = columns[focus];
    const next = { ...state, columns };

    switch (action.type) {
      case 'focus-column':
        if (!column) return state;
        next.focus = clamp(focus + action.delta, 0, columns.length - 1);
        break;
      case 'focus-tab': {
        if (!column) return state;
        const index = clamp(column.windows.indexOf(column.active) + action.delta, 0, column.windows.length - 1);
        columns[focus] = { ...column, active: column.windows[index] };
        break;
      }
      case 'focus-window': {
        const index = columns.findIndex(({ windows }) => windows.includes(action.id));
        if (index < 0) return state;
        columns[index] = { ...columns[index], active: action.id };
        next.focus = index;
        break;
      }
      case 'set-policy':
        next.policy = action.policy;
        break;
      case 'set-center-single':
        next.centerSingle = action.enabled;
        break;
      case 'resize':
        next.width = action.width;
        next.height = action.height;
        break;
      case 'set-preset':
      case 'set-width': {
        const width = action.type === 'set-preset' ? presetWidth(state.width, action.preset) : action.width;
        if (!column || !Number.isSafeInteger(width) || width < 1 || width > 65535) return state;
        columns[focus] = { ...column, width, expanded: false };
        break;
      }
      case 'toggle-expand':
        if (!column) return state;
        next.columns = columns.map((item, index) => ({ ...item, expanded: index === focus && !column.expanded }));
        break;
      case 'insert':
        columns.splice(focus + 1, 0, singleWindow(next.nextColumnId++, action.id, presetWidth(state.width, 'half')));
        next.focus = focus + 1;
        break;
      case 'remove':
        if (!column) return state;
        if (column.windows.length > 1) {
          columns[focus] = withoutActive(column);
        } else {
          columns.splice(focus, 1);
          next.focus = Math.min(focus, columns.length - 1);
        }
        break;
      case 'move-column':
      case 'stack': {
        const { delta } = action;
        if (!column || (delta !== -1 && delta !== 1)) return state;
        const target = focus + delta;
        const neighbor = columns[target];
        if (!neighbor) return state;
        next.focus = target;
        if (action.type === 'move-column') {
          columns[focus] = neighbor;
          columns[target] = column;
        } else {
          columns[target] = { ...neighbor, windows: [...neighbor.windows, column.active], active: column.active };
          if (column.windows.length > 1) columns[focus] = withoutActive(column);
          else {
            columns.splice(focus, 1);
            if (delta === 1) next.focus--;
          }
        }
        break;
      }
      case 'split': {
        const { delta } = action;
        if (!column || column.windows.length < 2 || (delta !== -1 && delta !== 1)) return state;
        columns[focus] = withoutActive(column);
        next.focus = delta === -1 ? focus : focus + 1;
        columns.splice(next.focus, 0, singleWindow(next.nextColumnId++, column.active, column.width));
        break;
      }
      default:
        throw new Error(`Unknown layout action: ${action.type}`);
    }

    const focused = next.columns[next.focus];
    if (focused?.id !== column?.id) next.previousFocusId = focused ? column?.id ?? null : null;
    next.offset = focusOffset(next);
    return next;
  }

  function createSpaces(layouts) {
    return { activeSpace: 0, spaces: layouts.map(createLayout) };
  }

  function transitionSpaces(state, action) {
    const { activeSpace, spaces } = state;
    if (action.type === 'select-space') {
      const { index } = action;
      if (!Number.isInteger(index) || !spaces[index] || index === activeSpace) return state;
      return { ...state, activeSpace: index };
    }
    const layout = transition(spaces[activeSpace], action);
    if (layout === spaces[activeSpace]) return state;
    const updated = [...spaces];
    updated[activeSpace] = layout;
    return { ...state, spaces: updated };
  }

  const api = { PRESETS, createLayout, createSpaces, project, transition, transitionSpaces };
  if (typeof module === 'object' && module.exports) module.exports = api;
  else root.ScrollingLayout = api;
})(globalThis);
