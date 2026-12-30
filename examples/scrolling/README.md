# Scrolling layout lab

Open [`index.html`](index.html) directly in a browser. No build, server,
installation, network access, or yabai process is needed. The page only moves
mock windows on a simulated display; it does not read or control real windows.

From the repository root on macOS:

```nu
/usr/bin/open examples/scrolling/index.html
```

## Try it

- **Simulated Spaces:** Choose **Space 1** or **Space 2**. Each remembers its
  columns, active tabs, focus, display dimensions, scroll settings, and exact
  viewport position when you switch away. Controls affect only the selected Space.
- **Focus:** Click a window or a stack tab, or use the focus buttons. With
  keyboard focus inside the simulated display, use **←/→** for columns and
  **↑/↓** for tabs. Each stack remembers its own active tab.
- **Scroll:** Reveal scrolls only as far as needed, aligns oversized columns at
  their leading edge, and stops at the ribbon ends. Center always centers the
  focused column, leaving blank space at an end if necessary. Center on overflow
  centers when the focused column and the last focused column cannot fit together
  (including any gap or intervening columns); otherwise it uses Reveal.
- **Center single column:** Keep a lone column at its stored width and center it,
  regardless of scroll policy. With this off, a lone column fills any unused
  width; adding a neighbor restores its stored width.
- **Widths:** The **⅓**, **½**, and **⅔** buttons set the focused column's stored
  width using the current display width. For an exact width, enter 1–65,535 whole pixels
  and choose **Set width**. Moving focus, resizing the display, and adding or
  closing other windows do not recompute stored widths. The readout shows both
  the stored and layout width for comparison.
- **Fit display:** Toggle a temporary viewport-width override on the focused
  column, even when **Center single column** is on. Fitting another column
  restores the first; setting the width also exits Fit on that column.
- **Arrange columns:** **Move left/right** swaps the whole focused column with
  its neighbor. **Stack left/right** transfers only the active tab to a neighbor,
  removing the source column if it becomes empty. **Split left/right** takes the
  active tab out of a stack into a new column with the source's stored width.
  Focus follows the moved column or tab.
- **Windows:** **New window** inserts a half-width column to the right of focus.
  **Close window** removes the active tab, not the whole stack.
- **Resize:** Drag the display width and height sliders. The yellow outline
  below the display shows its position relative to the whole ribbon. Resizing
  the browser itself only scales the drawing, not the model. **Reset lab**
  restores both Spaces to their starting state and selects Space 1.

## Model tests

From the repository root, with Node.js 20 or later:

```sh
node --test examples/scrolling/layout.test.cjs
```

The page and the tests use the same `layout.js`. The model keeps each Space's
ordered columns, their pixel widths and active tabs, and the viewport's dimensions
and offset. The browser in `app.js` sends actions to the model and draws the active
Space's projected frames. This is a sandbox, not a yabai layout mode or an API proposal.
