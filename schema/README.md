# Editing `yabai.jsonc`

Associate [yabai.schema.json](yabai.schema.json) with `yabai.jsonc` in your
editor. This self-contained JSON Schema (draft 7) selects the settings, policies
and keyboard actions available for the file's `version`. Use a local copy from
the same revision as your yabai binary. **Do not add `$schema` to the config**:
yabai rejects unknown keys.

To require a specific version, use [yabai-v1.schema.json](yabai-v1.schema.json),
[yabai-v2.schema.json](yabai-v2.schema.json) or
[yabai-v3.schema.json](yabai-v3.schema.json) instead. Keep `yabai.schema.json`
beside the versioned file so its relative reference resolves offline. Associate
only one of these files with a given config.

## VS Code

Merge these entries into **User Settings (JSON)**. Replace the example URL with
the absolute file URI of the schema. If you pass a custom filename to
`--config-jsonc`, change both patterns to match it.

```json
{
  "files.associations": { "yabai.jsonc": "jsonc" },
  "json.schemas": [
    {
      "fileMatch": ["**/yabai.jsonc"],
      "url": "file:///Users/me/src/yabai/schema/yabai.schema.json"
    }
  ]
}
```

## Neovim with `jsonls`

With Neovim 0.11+, `nvim-lspconfig` and `vscode-json-language-server`, add
this association to your `jsonls` configuration before enabling the server.
Replace the path with the location of your schema.

```lua
vim.lsp.config('jsonls', {
  settings = {
    json = {
      validate = { enable = true },
      schemas = {
        {
          fileMatch = { '**/yabai.jsonc' },
          url = vim.uri_from_fname('/Users/me/src/yabai/schema/yabai.schema.json'),
        },
      },
    },
  },
})
vim.lsp.enable('jsonls')
```

## Check before reloading

Use JSON with `//` or `/* ... */` comments, but no trailing commas. Try
[the policy example](../examples/yabai.jsonc) or
[the keyboard example](../examples/native-hotkeys.jsonc). Always run:

```sh
yabai --check-config ~/.config/yabai/yabai.jsonc
```

The native parser is authoritative. Editor checks cover structure, allowed
fields, enums and common ranges. They cannot reliably check duplicate keys,
UTF-8 byte and aggregate limits, float rounding, individual track weight
overflow, `min_width` versus `max_width`, POSIX regular expressions, names and
references, keyboard layout conflicts or case ordering. `--check-config` does
not prepare runtime targets or check permissions.

To run the parity suite on the build host, install `jsonschema==4.26.0` in a
Python 3.10+ environment, then run `make debug` and
`python3 tests/config_schema_test.py` from the repository root. The tests use
the local schemas and `bin/debug/yabai --check-config`, not a running daemon.
