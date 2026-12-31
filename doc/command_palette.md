# Yabai command palette

Run `yabai --palette` to open the built-in picker. Empty input shows recent picks followed by the command catalog. Type to search commands, windows by title or app, Spaces by label or number, Safari tabs by title, and saved layout templates by name. Use `window:`, `space:`, `tab:`, `cmd:`, or `template:` to narrow results; for example, `tab: docs`. Search is case- and accent-insensitive. Use ↑/↓ to select or Escape to cancel.

| Result | Return or double-click | Shift–Return |
| --- | --- | --- |
| Command | Run the command | Run the command |
| Window | Jump to the exact window | Bring the window to the current Desktop Space and focus it |
| Space | Focus the Space | Send the previously focused window to that Space without following it |
| Safari tab | Select the tab in its Safari window | Select the tab in its Safari window |
| Layout template | Preview on the current Space, then optionally apply | Preview on the current Space, then optionally apply |

The native picker takes a snapshot and rechecks the selected window or Space before acting. Results identify their type, such as **Window**, **Safari Tab**, **Space**, or **Command**. After you move the selection or click a row, late results won't change which item Return activates. If that item disappears, select another one or change the query. Closed windows, changed destinations, and changes to the focused window before sending are rejected rather than silently targeting a different one. Move and focus operations still depend on your macOS layout and permissions. If an action fails, the native picker stays open and shows the error; a rejected summon does not fall back to jumping to the window.

Safari results include background tabs in every Safari window, not just the active tab. The first search in the native picker with Safari running can ask for macOS **Automation** permission (Alfred uses existing Automation permission without blocking on a consent dialog). If you decline, commands, windows, and Spaces still work. Search distinguishes unavailable sources from sources that returned no matches; reopen the native palette to retry an unavailable source. To enable tabs later, allow Safari under the requesting app in **System Settings → Privacy & Security → Automation**, then reopen the palette. The picker reads tab titles, not URLs, history, or page contents, and does not launch Safari if it isn’t running.

The command catalog includes directional focus, swap and move, float and zoom toggles, Space and display navigation, layout changes and undo/redo, **Reload Configuration**, and **Open Workspace Overview**. Commands with a known layout restriction show a hint such as **Requires a BSP Space**. Other restrictions are still checked by the daemon on execution. The picker does not evaluate arbitrary shell commands.

Use **Mark Focused Window** to add, change, or remove a mark. Once marked, a window matches that name even if its title changes; for example, search `window:review`. Marks have the usual yabai lifetime and naming rules.

Previews list the template’s layout and slot assignments. Applying is a separate confirmation and uses strict matching. The picker rechecks the file, preview, and Space after confirmation; the daemon also guards the destination Space on apply. If anything changes, reopen the preview before applying.

The native picker and Alfred share up to 12 recent picks across logins and show at most five live matches above the command catalog. The cache stores fingerprints and result types only, not search text, window or tab titles, or URLs. Clear it with `defaults delete com.markfeinstein.yabai.palette recentSelections`.

When available, the palette shows matching yabai-native shortcuts from the daemon's current keyboard mode. A **conditional** shortcut depends on which app or window is focused; a **robust** focus shortcut also supports geometric fallback. These are descriptions of configured bindings, not a guarantee that a shortcut will fire in the current context. Multi-action bindings, bindings that change modes, and external bindings (such as skhd) aren't shown. Hover over a shortcut to see its full chords and any robust or conditional qualifiers. Alfred shows the compact chords in the result subtitle.

The built-in picker is near-black and borderless. It opens with the caret in an empty search field, and has no footer or visible scroll bar. Results still scroll. In Alfred, the workflow uses your Alfred theme.

To open the picker with Control–Option–Space, add this binding to `keyboard.bindings` in your native JSONC config. The running daemon must support `open_command_palette`; there is no default binding.

```jsonc
{
  "key": "space",
  "modifiers": ["ctrl", "alt"],
  "repeat": false,
  "cases": [{ "disposition": "consume", "action": { "type": "open_command_palette" } }]
}
```

External launchers can still run `yabai --palette` directly.

## Alfred (optional)

Open [Yabai Commands.alfredworkflow](../examples/alfred/Yabai%20Commands.alfredworkflow) to import it into Alfred with Powerpack. Type `yabai` followed by a query in Alfred and press Return on a result. Use Shift–Return for a window or Space’s alternate action. Alfred uses the same commands, windows, Spaces, Safari tabs, and filtering as the native picker.

The workflow checks common Nix, Homebrew, and application install paths. If it finds the wrong build, or can't find yours, set its `YABAI_BIN` workflow variable to the full path of the executable that supports `--palette`. Use Alfred's workflow debugger to see errors from the selected command. The workflow does not install or start yabai.

The workflow source is in [`examples/alfred`](../examples/alfred). To rebuild the importable file after editing it, run `python3 scripts/build-alfred-workflow.py` from the repository root. Python is not required to use the exported workflow.

For another launcher, the list is available without opening a window. It still works when the daemon is unavailable; in that case, shortcut labels are omitted:

```sh
yabai --palette --alfred 'focus east'
yabai --palette --run focus-right
```

Pass the selected result's `arg` (or `mods.shift.arg` for an enabled alternate) as a single argument to `--run`. It is an opaque selection, not shell source. Do not run results or modifier alternatives with `valid: false`. Windows and Spaces require a responding yabai daemon; Safari tabs require a running Safari instance and Automation access.
