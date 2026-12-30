# Shift drag zones

Install a runtime map from `yabairc` or a terminal. Start a normal managed move (or an enabled native tile drag), then hold Shift while dragging and releasing inside a highlighted zone. The filled region selects an action; outlines indicate alternatives. Outside the zones normal drop handling applies.

```sh
yabai -m zones --set '[{"rect":[0,0,25,100],"track":1},{"rect":[25,0,50,100],"stack":"editor"},{"rect":[75,0,25,100],"float":true}]'
```

Each rectangle is `[left,top,width,height]` in whole percentages of the destination tiling area. First match wins. Specify exactly one action:

- `track`: swap with the top window of an occupied, one-based column or row.
- `stack` or `swap`: target a window mark on the destination Space. For a marked template slot, `swap` exchanges its occupant; it does not change the template or reassign marks.
- `display`: send to the current Space of a named display preference.
- `float`: untile on the same Space and apply the percentage rectangle as a grid.

Ordinary command restrictions apply. Display transfers reject native fullscreen Spaces. Swaps between different leaves require a single window in each leaf so that unrelated stack members cannot move. A missing target cancels the zone operation. `yabai -m zones --set '[]'` clears all zones. The map is limited to 16 entries and 8192 bytes; invalid maps leave the previous one intact. Restarting the daemon clears it.

Run `clang -framework Cocoa tests/drop_zones.m -o "$TMPDIR/zone-test" && "$TMPDIR/zone-test"` to test parsing, replacement and hit testing.
