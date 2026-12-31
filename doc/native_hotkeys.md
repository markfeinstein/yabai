# Native keyboard control and workflow engine

Yabai schema version 3 adds a typed global-hotkey engine under the top-level
`keyboard` object. The complete skhd-parity configuration is in
[`examples/native-hotkeys.jsonc`](../examples/native-hotkeys.jsonc).

## JSONC schema

```jsonc
{
  "version": 3,
  "keyboard": {
    "enabled": true,
    "bindings": [ /* default-mode bindings */ ],
    "modes": [ /* transient input modes */ ]
  }
}
```

This `keyboard.modes` array is independent of the existing top-level `modes`
array used for declarative Space-policy overlays. Keyboard mode is process-local
and transient; Space-policy mode remains managed by the `yabai -m mode` domain.

### Bindings

```jsonc
{
  // Use either a named key or a physical hardware keycode.
  "key": "h",
  // "keycode": "0x04", // integers and 0x-prefixed strings are accepted
  "modifiers": ["cmd", "ctrl", "alt", "shift"],
  // Defaults to true. A false value still consumes repeated events when the
  // selected disposition consumes; it only suppresses repeated actions.
  "repeat": true,
  "cases": [
    {
      "application": {
        "bundle_id": "com.example.Application",
        "name": "Compatibility Display Name"
      },
      "window": { "title_prefix": "Settings - " },
      "disposition": "pass_through"
    },
    {
      // An omitted application is the wildcard/default case. It must be last.
      "disposition": "consume",
      "transition": "resize",
      "action": { "type": "focus_window", "direction": "west" }
    }
  ]
}
```

Single-character named keys are resolved through the selected keyboard layout
when the configuration is loaded; use `keycode` when a binding must stay on a
physical key position. Reload after changing input sources. Named special keys
include arrows, `space`, `return`/`enter`, `tab`, `escape`, `backspace`,
`delete`, `home`, `end`, `page_up`, `page_down`, F1 through F20, and keypad
keys `keypad_0` through `keypad_9`, `keypad_decimal`, `keypad_multiply`,
`keypad_plus`, `keypad_clear`, `keypad_divide`, `keypad_enter`,
`keypad_minus`, and `keypad_equals`.

Modifiers are `cmd`, `ctrl`, `alt`, `shift`, and `fn`. `hyper` expands to
Cmd-Ctrl-Alt-Shift. Bindings may require `left_` or `right_` variants of Cmd,
Ctrl, Alt, and Shift. Synthetic keys accept generic modifiers and `fn`, but not
sided modifiers because CoreGraphics posts modifier flags rather than a
physical left/right modifier transition. macOS annotates navigation-key events
with `SecondaryFn` even when the physical Fn key is not pressed. An explicitly
authored `fn` binding wins first; otherwise yabai ignores that system-added flag
for arrows, Home/End, Page Up/Down, and Forward Delete so ordinary bindings such
as Ctrl+Arrow remain portable.

Application matching is exact. When both `bundle_id` and `name` are present,
both must match. Bundle identifiers are preferred because display names are
mutable; name-only matching exists for applications such as the current
`Rex Beta` build whose compatibility configuration already uses its display
name.

A case may also contain a `window` condition with exactly one nonempty selector:
`title` for an exact title or `title_prefix` for a prefix match. Application and
window conditions on the same case must both match. Put more-specific window
cases before a general application case; this lets a terminal window pass a
chord through while an auxiliary settings window routes the same chord to
native focus.

Bindings with the same keycode and modifier set conflict within one input mode.
Application and window alternatives therefore belong in one binding's ordered
`cases` array. A case with neither condition is the optional default; it must be
unique and last.

### Event dispositions

- `consume`: suppress the original event and run an action and/or transition.
- `consume_only`: suppress the original event without side effects.
- `pass_through`: deliver the event to the focused application unchanged.
- `remap`: suppress the event and run exactly one `synthesize_key` action.

The event tap decides the disposition before returning from its callback. This
is what prevents native actions such as macOS Cmd-H from racing the configured
behavior.

### Input modes

```jsonc
{
  "name": "resize",
  "capture_unbound": true,
  "timeout_ms": 3000,
  "bindings": [ /* same binding schema */ ]
}
```

The implicit default mode uses `keyboard.bindings`. A binding case changes mode
with `"transition": "mode-name"`; `"transition": "default"` exits a mode.
Transitions happen synchronously in the event callback, while window-management
actions remain queued. `capture_unbound` consumes otherwise-unmatched key-down
and key-up events in that mode. Optional `timeout_ms` (1 through 3,600,000)
returns to `default` after the mode has been idle for that interval.

`yabai -m query --keyboard-mode` returns the current mode as JSON. Mode changes
also refresh the menu-bar tooltip and emit the `keyboard_mode_changed` signal
with `YABAI_KEYBOARD_MODE` in the subscriber environment.

A successful configuration reload installs the complete new keymap atomically
and resets keyboard mode to `default`. A rejected reload retains both the old
keymap and its active mode. Process restart also begins in `default`.

### Inspecting shortcuts

- `yabai -m keyboard --list` returns JSON with `enabled`, `mode`,
  `capture_unbound`, `timeout_ms` (zero when unset), and `bindings` in loaded
  order for the active mode. Each binding includes its resolved numeric
  `keycode`, normalized `modifiers`, `repeat`, and ordered `cases`. A case
  shows its configured application and window conditions, disposition, actions,
  and transition (a mode name or `null`). Empty conditions are wildcards.
- `yabai -m keyboard --explain ctrl+h` evaluates a hypothetical fresh key-down
  against the loaded keymap, current mode, and the same cached application and
  focused-window context used by the event tap. It returns JSON.

A chord is one argument: zero or more `+`-separated modifiers followed by a
named key or hexadecimal hardware keycode such as `0x04`. Use the configuration
modifier names, including `hyper` and `left_`/`right_` variants. Generic
modifiers do not assume a side; to inspect both sides pressed together use
both sided names, e.g. `left_ctrl+right_ctrl+h`. Use `space` and `keypad_plus`
for those keys. Named keys use the same resolver as the config loader and the
current input source; if it changed since reload, hexadecimal keycodes from
`--list` still refer to the installed bindings. To model a navigation event
carrying SecondaryFn, include `fn`; the matcher tries the exact binding first,
then the ordinary navigation binding if no exact binding owns the chord.

An explanation gives `matched`, `outcome` (`matched`, `no_matching_case`,
`unbound`, or `disabled`), and `delivery` (`consumed` or `passed_through`).
A mode with `capture_unbound` can consume a chord even when `matched` is false
and `disposition` is `null`. `binding_index` and `case_index` are zero-based
and `null` when no binding or case was selected. `case_reasons` follows the
binding's case order: each entry is `matched`, `not_reached` (after a match),
or the first rejecting condition (`bundle_id_mismatch`,
`application_name_mismatch`, `window_title_unavailable`, `title_mismatch`,
`title_prefix_mismatch`). `implicit_fn_fallback` indicates that a binding was
found after removing SecondaryFn. The explanation shows the selected
`disposition`, ordered `actions`, and `transition` without executing them or
changing the mode, focus, or key delivery. It does not print the actual
focused window's title or the running application's identity. `--list` only
includes predicates and action arguments that were written in the config.

### Shortcut cheat sheet

`yabai -m keyboard --show` queues a scrollable panel on the display under the
pointer. It shows the active mode's `--list` bindings, with readable key labels
from the current layout where available, physical keycodes, and each binding's
cases in priority order. The panel does not activate yabai or take keyboard
focus. Use its **Close** button to dismiss it, or let it close after 20 seconds
or when the mode or keymap changes. Running `--show` again rebuilds the panel
on the display currently under the pointer, reads the current keyboard layout,
and starts a fresh timeout. No dismissal key is intercepted.

To bind the panel, add a binding like this to the mode where you want it (choose
an unused chord):

```jsonc
{
  "key": "/",
  "modifiers": ["ctrl", "alt"],
  "repeat": false,
  "cases": [{
    "disposition": "consume",
    "action": { "type": "yabai_command", "arguments": ["keyboard", "--show"] }
  }]
}
```

### Native actions

An `action` is either one typed object or an ordered array of typed objects.
Arrays execute in order and stop at the first failure, so later actions depend
on earlier success. For example, move-and-follow is:

```jsonc
"action": [
  { "type": "move_window_to_space", "index": 4 },
  { "type": "focus_space", "index": 4 }
]
```

Supported primitives and workflows are:

| Type | Fields | Behavior |
| --- | --- | --- |
| `focus_window` | `direction`, optional `robust`, `boundary`, `on_boundary`, `include_floating` | Directional focus, with optional search scope, edge behavior, and floating windows. |
| `warp_window` | `direction` | Warp the focused managed window. |
| `resize_window` | `handle`, `dx`, `dy` | Relative edge/corner resize. |
| `change_window_ratio` | `delta` | Relative BSP ratio change. |
| `adaptive_resize` | `direction` | Existing shrink/grow/edge fallback behavior. |
| `toggle_floating` | — | Toggle focused-window floating. |
| `toggle_zoom_fullscreen` | — | Toggle yabai zoom-fullscreen. |
| `rotate_space` | `degrees` | Rotate by 90, 180, or 270 degrees. |
| `set_space_layout` | `layout` | Set BSP, stack, float, or accordion layout. |
| `balance_space` | — | Balance both axes. |
| `focus_space` | `index` | Focus a Mission Control Space index. |
| `focus_recent_space` | — | Return to the last focused Space, like `space --focus recent`; no action without history. |
| `focus_occupied_space` | `direction` | Previous/next occupied Space on the focused display, with wrapping. |
| `move_window_to_space` | `index`, optional `follow` | Move the focused window. `never` (default) stays behind; `always` switches to the destination and focuses the window; `if_visible` focuses it only if the destination was already visible and remains visible. A failed focus does not undo the move. |
| `close_window` | — | Close the focused window. |
| `close_other_windows` | — | Close every other non-minimized window on the current Space, continuing after failures. |
| `cycle_space_layout` | — | BSP → stack → horizontal accordion → vertical accordion → BSP. |
| `reload_configuration` | — | Run the native transactional reload. |
| `open_command_palette` | — | Open the command palette as a separate native client. Set `repeat: false` on the binding. |
| `restart_service` | `label` | Spawn `/bin/launchctl kickstart -k gui/UID/LABEL`; launchd owns replacement. |
| `yabai_command` | `arguments` | Execute any ordinary yabai message in process, without a client subprocess; arguments start with the domain. |
| `synthesize_key` | key/keycode and modifiers | Post a tagged synthetic chord to the active GUI session. |
| `focus_or_launch` | `bundle_id` | Focus a running app or queue an asynchronous launch. |
| `focus_or_hide` | `bundle_id` | Hide the app if it is frontmost; otherwise focus it if running. |
| `cycle` | `bundle_id` | Focus the next eligible window of a running app. |
| `summon` | `bundle_id` | Focus an eligible existing window on the active Desktop, moving it there if necessary. |
| `new_window` | `bundle_id` | Ask an already-running app to make a window via a native Apple event. |

Directions are `west`, `south`, `north`, and `east`. Adaptive resize directions
also include `shrink` and `grow`. Resize handles are `top`, `bottom`, `left`,
`right`, and their underscore-separated corner combinations.

## Runtime architecture

1. The schema parser validates the complete candidate model, including keys,
   modifiers, actions, mode references, application cases, and trigger
   conflicts. Diagnostics retain the JSON path and source location.
2. Declarative publication swaps the installed immutable model while the hotkey
   manager lock is held. The old model is retired only after the pointer swap.
3. A `kCGHIDEventTap` at the head of the HID stream listens only for key-down
   and key-up events. Disabled-by-timeout and disabled-by-user-input callbacks
   re-enable it.
4. The callback reads only the immutable keymap, active mode, cached
   frontmost-app identity, and cached focused-window title. It decides
   consume/pass-through synchronously,
   performs mode transitions, copies at most 16 POD actions into a small job,
   and posts `HOTKEY_ACTION` to yabai's normal event loop.
5. The event-loop worker executes typed operations directly against yabai's
   managers. No `yabai -m` subprocess is created.
6. Synthetic events carry a private `kCGEventSourceUserData` tag. The event tap
   always passes tagged events through, preventing recursion.

The frontmost bundle identifier and display name are refreshed from
`NSRunningApplication` when yabai commits an application-front-switch event.
No arbitrary typed key data or unrelated keyboard activity is logged.

## Higher-level behavior

### Application actions

These actions take only `type` and `bundle_id`. The identifier is required,
case-sensitive, and must contain 1–255 ASCII letters, digits, hyphens, or
periods, including at least one letter or digit. Display names, paths, glob
patterns, and command arguments are not accepted. For example:

```jsonc
"action": { "type": "focus_or_launch", "bundle_id": "com.apple.Safari" }
```

If multiple processes have that exact identifier, yabai targets the frontmost
matching process, or the lowest matching PID when none is frontmost. To focus a
window, yabai prefers an eligible window on the active Space, then one on a
visible Space on another display, then one on another Space. Within each group,
it prefers the app's last AX-focused window, then yabai's previously focused
window, then the lowest window ID. Candidates must be tracked and eligible
under the normal window rules, with known Space membership. Window selection
skips minimized, ordered-out, and scratchpad windows. Focusing a window is
verified against actual Accessibility focus; an unconfirmed focus fails and
does not launch another instance. Native fullscreen windows can be focused
and cycled normally when macOS permits it; these actions do not toggle
fullscreen or explicitly switch Spaces.

- `focus_or_launch` launches only if the app is not running. For a hidden app,
  or one with no eligible window, the two focus actions instead unhide (if
  needed) and activate the running app, verifying its PID became frontmost.
  They do not explicitly deminimize, reopen, or create windows.
- `focus_or_hide` sends a hide request only to the currently frontmost matching
  app. If the app is not running, the action fails without launching it.
- `cycle` starts with the usual focus preference if there is no eligible
  focused window of the target app. Otherwise it visits eligible windows in
  ascending window-ID order with wraparound, regardless of Space. A single
  eligible window focuses normally and stays focused on subsequent presses.
- `summon` uses the same preference among summonable windows. Its destination
  is the active user Desktop. If the window is already there it only focuses
  it. Otherwise the window must belong to one user Desktop and not be sticky
  or in native fullscreen. The normal Space move path preserves tiling and
  rule settings; yabai reads back actual destination membership before raising
  the window. A failed or unverified move stops the action without focusing
  the window or attempting a second move. Summon does not override rules on
  newly created windows or change any Space settings.
- `cycle` and `summon` fail without side effects if the app is not running, is
  hidden, or has no eligible window.
- `new_window` sends only the standard Apple-event “make window” request to
  the matching running process. New window creation is app-dependent; success
  means the app acknowledged the request, not that a window is already
  visible. No launch, reopen, focus, or synthetic shortcut is used as a
  fallback. If macOS does not confirm Automation permission, yabai sends no
  event. A denied or unsupported request or a missing reply fails without
  prompting or retrying. The bounded reply wait runs on the action worker,
  never the main or tap thread.

Launches use macOS's async application-open API and do not request a new
instance. Repeated requests for the same bundle ID while a launch is pending
are coalesced. Success in an action sequence means the launch was queued (or
already pending); subsequent actions do not wait for the app, a window, or
focus. The completion owns its identifier independently of the current
keymap and releases pending-launch state even when macOS reports an error.
Use `"repeat": false` for app toggles or window creation to avoid repeated
requests when a key is held.

### Directional focus and boundaries

The CLI accepts the same policies after `window [selector] --focus` or `--focus-robust` and a direction. For example: `yabai -m window --focus east --boundary display --on-boundary wrap --include-floating off`. Each option is optional and may occur once. Use `on` or `off` for floating windows. A policy-bearing command must end the message.

With none of the three boundary options set, `focus_window` keeps its original
behavior: ordinary focus uses the managed neighbor and fails if there is none;
`"robust": true` adds a geometric fallback across visible displays and treats a
complete search with no neighbor as a successful no-op.

```jsonc
"action": { "type": "focus_window", "direction": "east",
            "boundary": "display", "on_boundary": "wrap", "include_floating": false }
```

The optional fields are independent:

- `boundary` scopes the search to the origin window's Space (`space`), the
  current Space and physical display of the origin (`display`), or each
  display's current Space (`all_displays`). Directional focus does not switch
  to a hidden Space. With a policy option set, the default scope is `space`
  for ordinary focus and `all_displays` for robust focus.
- `on_boundary` is `stop` (successful no-op), `fail` (stop the action
  sequence), or `wrap` (focus the opposite edge of the same scope). `wrap`
  also succeeds without moving if there is no other eligible window. The
  default is `fail` for ordinary focus and `stop` for robust focus.
- `include_floating` accepts `true` or `false`. `false` restricts the search
  to managed windows. `true` also allows floating and other tracked unmanaged
  windows. The default is `false` for ordinary focus and `true` for robust focus.

A policy search prefers the managed neighbor if it passes the scope and window
filters. Otherwise it looks for a window in the requested half-plane, ranking
by the distance along the requested axis, then perpendicular distance, then
window ID. At the edge, `wrap` picks the window farthest in the opposite
direction, then uses the same perpendicular and ID tie-breaks. Hidden, minimized,
ordered-out, and invalid windows are not candidates. Missing scope or inventory
information is a failure, not an edge; a failed focus does not cause a wrap.
`--list` and `--explain` show these fields when supplied in the keymap.

#### Robust focus

Without explicit policy options, robust focus first uses normal managed-window
directional focus and verifies a match with the target window ID. If that fails,
it examines visible, non-minimized
windows on each display's current Space, calculates centers, filters to the requested
half-plane, and chooses the lexicographic minimum of:

1. requested-axis distance;
2. secondary-axis distance;
3. total squared distance.

With or without explicit policy options, robust focus raises the selected
window and verifies the result. If the target still does not own focus, yabai
activates its `NSRunningApplication` and checks the ID again.
If a focus request hasn't settled on the first read, the action worker waits up
to 12 ms for a matching Accessibility notification and checks the ID again.
An unconfirmed attempt fails the sequence; a complete search with no neighbor is a no-op.

### Occupied-Space navigation

Yabai obtains Spaces from the focused display, always includes the current
Space, includes other Spaces only when their window inventory is non-empty,
sorts by Mission Control index, then focuses the previous or next entry with
wraparound.

### Adaptive resize

- shrink: ratio -0.05, then bottom-right -50/-50;
- grow: ratio +0.05, then bottom-right +50/+50;
- west: left -50, then right -50;
- south: bottom +50, then top +50;
- north: top -50, then bottom -50;
- east: right +50, then left +50.

## Permissions and lifecycle

The active keyboard tap uses the same stable, signed
`/Applications/Yabai.app` identity and **Accessibility** grant required for
window operations and synthetic event posting. It does not require the separate
Input Monitoring grant, which applies to listen-only event access. No scripting
addition is required.

On first use, enable Yabai in System Settings → Privacy & Security →
Accessibility.

The tap is created only when `keyboard.enabled` is true. It runs on a dedicated
run-loop thread so menu-bar or Accessibility work on the main thread cannot
delay system-wide key disposition. It is installed and removed with yabai's
application lifecycle. Reload can replace a live keymap,
disable input handling, or enable it without a daemon restart. If a newly
enabled tap cannot be created, yabai warns and keeps window management running.
Check the Accessibility grant and whether macOS Secure Input is active. Secure
Input temporarily suspends global keyboard taps, commonly while a password
field is focused; `yabai --doctor` reports its current state.

`restart_service` delegates replacement to the configured launchd label. The
current daemon never attempts to exec its own successor. launchd's single job
instance plus yabai's existing lock file prevents duplicate daemons.

### Automation for new-window shortcuts

Automation is separate from Accessibility. The signed Yabai app can request
Automation access, but its signature does not grant it. If the target is
already listed under Yabai in System Settings → Privacy & Security →
Automation, enable it there separately from using the hotkey. The grant
applies to this signed Yabai identity and the selected target app; granting
access to Terminal or another helper does not grant it to Yabai.

If the target is not listed and access is not already granted by managed
policy, initial authorization needs a separate, explicit request from the
signed Yabai app. Yabai does not currently offer that request; pressing the
hotkey will neither show a consent dialog nor send the window request.

## Migration from skhd and shell helpers

1. Merge `examples/native-hotkeys.jsonc`'s `keyboard` object into the deployed
   yabai JSONC and set `version` to 3.
2. Set the `restart_service.label` to the actual user LaunchAgent label
   (`org.nixos.yabai` in the referenced Nix configuration).
3. Keep Rex's internal private binding:
   `ctrl+alt+cmd+[KeyH] → client.sidebar.toggle`.
4. Replace Rex and Neovim outer-edge helper calls with
   `yabai -m window --focus-robust DIRECTION`.
5. Add the Rex `Settings - ` window cases before the general Rex pass-through
   cases so Ctrl-H/J/K/L can leave Settings while terminal panes still receive
   those chords unchanged.
6. Validate with `yabai --check-config PATH` and reload with
   `yabai -m config reload`.
7. Stop skhd and exercise the acceptance matrix before removing it.
8. Remove the skhd package/service/generated config and activation hook.
9. Remove `focus-window-direction` and the skhd-only helper applications for
   relative Space focus, move-and-follow, layout cycling, adaptive resize,
   close-others, remapping, and restart.

Do not remove the Rex binding itself; yabai synthesizes the private chord that
Rex consumes.

## Test strategy

Automated tests cover:

- schema-version gating, raw and named keys, modifiers, application cases,
  conflicts, invalid transitions, unknown actions, and source paths;
- app-specific matching and wildcard fallback;
- synchronous mode entry/exit, capture-unbound behavior, and synthetic-event
  recursion avoidance;
- ordered action execution and stop-on-failure semantics;
- application action validation, reload ownership, inspector descriptions,
  focus and Space verification, and native requests using mocks;
- complete repository core tests and Apple Silicon debug compilation.

Real macOS acceptance should use the signed application bundle, with skhd
stopped, and verify:

1. Cmd-H is consumed in Rex and non-Rex apps;
2. Rex terminal windows receive Ctrl-H/J/K/L and Ctrl-Backspace unchanged;
3. Rex Settings windows route those chords through native directional focus;
4. robust focus reaches floating and unmanaged native windows;
5. resize and service modes capture unbound keys;
6. occupied-Space navigation skips empty Spaces and wraps;
7. all nine focus and move-follow bindings work by physical keycode;
8. reload failure preserves the old keymap and successful reload resets mode;
9. launchd restart restores the tap without creating a duplicate process;
10. synthetic Cmd-H remapping does not recurse.

For `new_window`, use an already-running app that handles “make window.”
Verify that the signed Yabai app can send the request with an existing grant,
and that with access denied or not yet granted, no window opens and no
Automation dialog appears.

On a signed, running test installation, also open the cheat sheet from a
terminal and from a `yabai_command` binding. Check that its rows agree with
`keyboard --list` and that the front app and focused window stay unchanged.
Scroll a long list, then click **Close**; verify that typing still goes to the
same window and that normal shortcuts continue to work while the panel is
visible. Reopen in a capture mode and verify that the displayed mode and cases
change, and that exiting the mode, reloading the keymap, or waiting 20 seconds
closes the panel. With the panel already open, repeat `--show` after moving the
pointer to a second display or changing the input source; placement and labels
should update while hardware keycodes stay stable. Also check a fullscreen
Space. Automated tests exercise the model and lifecycle decisions without
opening a panel.
