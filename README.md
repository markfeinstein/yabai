<!-- Please be careful editing the below HTML, as GitHub is quite finicky with anything that looks like an HTML tag in GitHub Flavored Markdown. -->
<p align="center">
  <img width="75%" src="assets/banner/banner.svg" alt="Banner">
</p>
<p align="center">
  <b>Tiling window management for the Mac.</b>
</p>
<p align="center">
  <a href="LICENSE.txt">
    <img src="https://img.shields.io/github/license/asmvik/yabai.svg?color=green" alt="License Badge">
  </a>
  <a href="doc/yabai.asciidoc">
    <img src="https://img.shields.io/badge/view-documentation-green.svg" alt="Documentation Badge">
  </a>
  <a href="https://github.com/asmvik/yabai/wiki">
    <img src="https://img.shields.io/badge/view-upstream_wiki-green.svg" alt="Upstream Wiki Badge">
  </a>
  <a href="CHANGELOG.md">
    <img src="https://img.shields.io/badge/view-changelog-green.svg" alt="Changelog Badge">
  </a>
  <a href="https://github.com/asmvik/yabai/releases">
    <img src="https://img.shields.io/github/commits-since/asmvik/yabai/latest.svg?color=green" alt="Upstream Version Badge">
  </a>
</p>

## About

<img align="right" width="40%" src="assets/screenshot.png" alt="Screenshot">

This fork of [yabai](https://github.com/asmvik/yabai) tiles windows on native macOS Spaces. It targets Apple Silicon on macOS 26 and 27. You can keep your `yabairc` and [skhd][gh-skhd] bindings, or move settings, rules and shortcuts into one [JSONC file](examples/native-hotkeys.jsonc).

### What this fork adds

| If you use… | Try this in the fork |
| --- | --- |
| Shell commands in a hotkey daemon | [Native shortcuts](doc/native_hotkeys.md) with app-specific actions, transient modes and a shortcut inspector. |
| A script that reapplies settings after docking | [Display and Space policies](doc/yabai.asciidoc) for weighted columns, rows, accordion layouts and BSP. |
| Keyboard commands to rearrange BSP tiles | Drag a title bar to a tile edge to insert there. The filled preview shows the destination; outlines show other tiles that will move. |
| A script to rebuild a layout | [Undo, redo and named recovery](doc/layout_history.md) for compatible arrangements of the same windows. |
| Signal actions that launch a command per event | Keep one process subscribed to a stream of JSON notifications. |
| A source build | [Nix and Home Manager](#home-manager) support source builds and pinned signed releases or nightlies. |

The menu-bar panel shows your Spaces. For ordinary tiling and native shortcuts, start with Accessibility permission and leave SIP enabled. Some features, including scripting-addition window opacity, require the optional Dock scripting addition. Window animations also require Screen Recording. See [requirements](#requirements-and-caveats) before enabling either.

See [workspace commands](doc/workspace_tools.md) for marks, display fallback chains, Space policy explanations, tree queries, reload previews and persistent layout templates. [Workspace diagnostics](doc/workspace_trace.md) covers redacted bundles and offline event replay. [Portable geometry tests](tests/portable/README.md) run without macOS frameworks.

### Try it

With this fork running, inspect a shortcut without sending a key, then compare the focused window's recorded placement with what the current rules would do:

```sh
yabai -m keyboard --explain ctrl+h
yabai -m window --explain
yabai -m rule --explain 123  # replace 123 with the window ID above
```

Watch focus and Space changes in another terminal. The first line is the current state. Press Ctrl+C to stop.

```sh
yabai -m subscribe window_focused space_changed
```

For a laptop and a wide monitor, use a display policy instead of hard-coding monitor numbers. This example uses BSP by default and gives external displays at least 2560 logical points wide three columns. The middle column gets twice the width of either side, and extra windows stack in the last column:

```json
{
  "version": 1,
  "config": { "layout": "bsp" },
  "displays": [
    {
      "match": { "builtin": false, "min_width": 2560 },
      "settings": { "layout": "columns", "track_limit": 3, "track_weights": "1,2,1" }
    }
  ]
}
```

Validate your file with `yabai --check-config ~/.config/yabai/yabai.jsonc`. Run `yabai --doctor` to check the installation without changing it.

[Docking profiles](doc/workspace_profiles.md) can preview or apply templates after a display change, including a bounded wait for missing windows. The [live state feed](doc/workspace_trace.md#live-state-feed) turns subscription events into inventory updates for scripts and status bars.

See [editor schema setup](schema/README.md) for native JSONC completion and validation. For geometry regressions, [capture and replay BSP decisions](doc/layout_decisions.md) separately from workspace diagnostics.

### Edit a workspace offline

Open [the workspace editor](examples/workspace/index.html) locally. Import a [redacted bundle](doc/workspace_trace.md) with a nonempty, template-compatible tree, swap slots, drag BSP dividers and export a version 1 template. The sample works without a daemon. The drawing is schematic: stacked and accordion members appear side by side or in a list, and display presets change the aspect ratio, not the live policy.

Export uses synthetic marks (`slot-42` for window 42), not app identities. Assign the corresponding marks to your intended windows using `yabai -m window 42 --mark slot-42` (this replaces any previous mark). Save the download under a new name such as `edited.json` in `~/Library/Application Support/yabai/templates/`, then use `yabai -m space --preview-template edited` before [applying](doc/workspace_tools.md). The editor never executes commands.

### Navigate and rearrange windows

- [Command palette](doc/command_palette.md): `yabai --palette` searches common actions, with an optional importable Alfred workflow.
- [Keyboard hints](doc/window_picker.md): `yabai -m window --hints swap` selects a swap target by label.
- [Focus boundaries](doc/native_hotkeys.md#directional-focus-and-boundaries): `yabai -m window --focus east --boundary display --on-boundary wrap` stays on one display.
- [Workspace overview](doc/workspace_overview.md): `yabai -m space --overview` opens a live schematic without screenshots.
- [Drop zones](doc/drop_zones.md): hold Shift during a drag to use a configured region.
- [Smart restore](doc/workspace_tools.md): `yabai -m space --preview-template desk --match smart` checks identities before ranking candidates.
- [Native state feed](doc/workspace_trace.md#live-state-feed): `yabai -m subscribe --state windows,spaces` streams inventory changes.

### Scrolling layouts

Open the [scrolling lab](examples/scrolling/README.md) locally to try focus-following scrolling, width presets and stacks on a simulated display. It doesn't move real windows. The [daemon layout](doc/scrolling.md) is separate: `yabai -m space --layout scrolling` keeps overflow windows parked at the edges of a native Space. See [example settings](examples/scrolling.jsonc).

## Building from Source

`make` creates an Apple Silicon debug binary at `bin/debug/yabai` with a macOS 26 deployment target. Optimized, AddressSanitizer, and ThreadSanitizer builds are available with `make release`, `make asan`, and `make tsan`, producing `bin/release/yabai`, `bin/asan/yabai`, and `bin/tsan/yabai`. The configurations coexist; use `make clean-debug`, `clean-release`, `clean-asan`, or `clean-tsan` to remove one, `make clean` to remove all build configurations, and `make distclean` to also remove archives under `release/`.

`make install` remains an optimized-build alias and does not copy files. `assets/icon/yabai.icns` is the application icon for app bundles (`Contents/Resources/yabai.icns` with `CFBundleIconFile` set to `yabai`); the Nix package installs it at `share/yabai/yabai.icns`, and `make app-icon` regenerates it from the full-bleed `assets/icon/icon-app.svg`. `make archive` writes installer-compatible archives under `release/`, with an `archive/` top-level directory. Run `make sign` explicitly before `make deploy`; deploy never invokes the signer and instead requires the existing optimized artifact to satisfy an explicit trusted `DEPLOY_REQUIREMENT` that pins a cryptographic signing identity (for example, an exact requirement containing the leaf certificate hash). It then installs that verified artifact and reloads the scripting addition. There is no permissive requirement default. If scripting-addition reload or service restart fails after final verification, deploy reports failure but retains the verified binary.

### Nix

The flake supports only `aarch64-darwin` on macOS 26 and 27. It requires the Xcode command line tools because yabai links against macOS system and private frameworks.

- `nix build` builds the optimized Apple Silicon binary and man page.
- `nix build .#head` builds an ad-hoc-signed `Yabai.app` from the pinned source revision.
- `nix run . -- --version` runs the flake package.
- `nix develop` enters a shell with the repository's build, test, and documentation tools.
- `nix flake check` builds the source package, application bundle, and Home Manager evaluation checks.

### Home Manager

The flake exports `homeManagerModules.yabai`. The module defaults to `head`, which means the exact source revision pinned by the consumer's `yabai` flake input; updating that input advances the build. Source builds are ad-hoc signed development bundles. Maintainers publish Developer ID-signed `Yabai.app` archives from a Mac using the local release command.

```nix
{
  inputs.yabai.url = "github:markfeinstein/yabai/main";

  outputs = { home-manager, nixpkgs, yabai, ... }: {
    homeConfigurations.mark = home-manager.lib.homeManagerConfiguration {
      pkgs = nixpkgs.legacyPackages.aarch64-darwin;
      modules = [
        yabai.homeManagerModules.yabai
        {
          home = {
            username = "mark";
            homeDirectory = "/Users/mark";
            stateVersion = "26.05";
          };

          programs.yabai = {
            enable = true;
            install.source = "head";
            settings = {
              version = 3;
              config.layout = "bsp";
            };
          };
        }
      ];
    };
  };
}
```

The module installs the selected application package, validates declarative `settings` with `yabai --check-config`, writes the default XDG configuration paths, and manages a direct `com.asmvik.yabai` GUI LaunchAgent. Disable any nix-darwin, Homebrew, or hand-written yabai agent before enabling it so two daemons cannot race for the same runtime resources. The module refuses to overwrite an unmanaged or locally modified `com.asmvik.yabai` plist unless `programs.yabai.service.force = true` is set explicitly.

By default the agent launches the immutable executable inside the selected package. A configuration that enables Home Manager's Darwin application copying can instead launch the stable copied bundle path so macOS privacy grants apply to the application users see in System Settings:

```nix
programs.yabai.service.executable =
  "${config.home.homeDirectory}/Applications/Home Manager Apps/Yabai.app/Contents/MacOS/yabai";
```

The service activation runs after Home Manager's `copyApps` step and refuses to load the agent if the configured executable does not exist or is not executable.

Home Manager can also ensure a minimum global count of ordinary Spaces after the service starts:

```nix
programs.yabai.spaces.ensureCount = 9;
```

Missing Spaces are created on the active display with `yabai -m space --create`; native-fullscreen Spaces do not count toward the requested total, and extra Spaces are never removed. When Spaces are added, the module reloads declarative settings so previously unavailable native rule targets can bind. Creation requires partial SIP disablement and a working scripting addition, and activation fails if the requested count cannot be reached. Leave the option at its default `null` to manage Spaces outside Home Manager.

Available installation sources are:

- `head`: compile the revision pinned by the flake input. This is the current default.
- `commit`: fetch and compile an explicit revision using `install.commit.rev` and its Nix source `hash`.
- `nightly`: install a signed nightly app archive pinned by `url`, unpacked `hash`, and `version`.
- `release`: install a signed release archive with the same pinned artifact metadata.

The `head` and `commit` application bundles use the development identifier
`com.markfeinstein.yabai.development`. They are ad-hoc signed in the Nix store, keeping
them distinct from the stable Developer ID requirement used by signed nightly and
release artifacts. Current macOS versions can reject a newly granted ad-hoc
Accessibility client even when its CDHash matches. For local source development, Home
Manager can sign only the copied development bundle during activation with an installed
Apple code-signing identity:

```nix
programs.yabai = {
  install.localSigning = {
    bundleIdentifier = "com.example.yabai.local-development";
    identity = "Developer ID Application: Example (TEAMID1234)";
    teamIdentifier = "TEAMID1234";
  };
  service.executable =
    "${config.home.homeDirectory}/Applications/Home Manager Apps/Yabai.app/Contents/MacOS/yabai";
};
```

The private key remains in the user keychain and the immutable Nix-store package is not
modified. Activation assigns the copied app a third identifier that must differ from the
ad-hoc source package, signs it, registers it with Launch Services, and verifies the
copied executable and app against that identifier, Apple certificate chain, and
configured team before starting the service. Keeping ad-hoc source, locally signed
source, and published artifacts on separate identifiers prevents TCC from reusing a
stale CDHash or production grant. Local signing is available only for `head` and
`commit`; published nightly and release artifacts are never re-signed.

For example, an explicit source revision uses:

```nix
programs.yabai.install = {
  source = "commit";
  commit = {
    rev = "8955858e10ec6bb04ec4bd8c17a443e94c02b200";
    hash = "sha256-...";
    version = "0.0.1-nightly.8955858e10ec"; # optional
  };
};
```

The module pins the latest verified signed stable release in `nix/release.json` and, after the first nightly is published, the latest verified nightly in `nix/nightly.json`. Selecting either channel only requires:

```nix
programs.yabai.install.source = "release";
# or
programs.yabai.install.source = "nightly";
```

After publication, the separate `pin-artifact.yml` workflow can verify the release checksum, Developer ID signature, stapled ticket, Gatekeeper assessment, and version metadata; calculate the normalized unpacked Nix hash; validate the module; and advance the matching metadata file on `main`. It rejects downgrades and immutable-tag metadata changes. Custom archives can still be selected explicitly with the `programs.yabai.install.release` or `programs.yabai.install.nightly` metadata options.

Artifact hashes are mandatory: the module never follows an unpinned mutable download. Release and nightly packages require the Developer ID identity `com.markfeinstein.yabai` from Apple team `GYXXG6S7KM`; the executable and enclosing bundle are checked against that requirement before and after the archive is copied into the Nix store. Only unsigned AppleDouble (`._*` / `__MACOSX`) archive sidecars are removed on unpack; the signed application bundle itself is never stripped, re-signed, or modified.

### Publish a release from your Mac

Release builds, signing, notarization, and publication are manual. Pushing a tag does not start a release job, and there is no scheduled nightly publisher. No GitHub runner is needed.

**One-time setup:** Use a native Apple Silicon Mac with macOS 26 or later, Xcode or Command Line Tools with a macOS SDK, Python 3, and GitHub CLI authenticated with write access to `markfeinstein/yabai`. Install the Developer ID Application identity (certificate and private key) for team `GYXXG6S7KM` in your macOS Keychain. Use `security find-identity -v -p codesigning` to find its SHA-1 fingerprint. Store an App Store Connect **Team API Key** for notarization in a local Keychain profile:

```sh
xcrun notarytool store-credentials yabai-release \
  --key /path/to/AuthKey_KEY_ID.p8 --key-id KEY_ID --issuer ISSUER_ID
```

Do not put the private key, passwords, or API credentials in this checkout. The script uses the Keychain profile and does not export the private keys. Set `YABAI_NOTARY_PROFILE` only if you used a different profile name.

**For each release:**

1. Use a reviewed copy of this script from `main`. For a new tag, the command selects the current tip of GitHub's `main`, not your working tree. Review the commit shown in the preview. If the tag already exists, the command uses it as-is and verifies that its commit is on `main`. Protecting `main` and restricting tag changes on GitHub are recommended: ancestry alone cannot prove review.
2. Run the preflight and then the release command. For a stable release, pass `vMAJOR.MINOR.PATCH` matching the source commit's `VERSION`. Use `--nightly` for today's UTC tag, or pass `nightly-YYYYMMDD` explicitly. Nightly binaries use `<base>-nightly.<date>.<commit>` and publish as prereleases.

   ```sh
   ./scripts/release-local --check --nightly
   YABAI_SIGNING_IDENTITY=DEVELOPER_ID_CERT_SHA1 ./scripts/release-local --nightly
   ```

   GitHub generates the notes for both channels, and the command shows the notes and exact commit before publication. `--check` creates neither a tag nor a release. For a real run, the command verifies packaging and refuses an existing release or draft, then builds and tests in a fresh checkout. It signs, notarizes, and staples the app and DMG, and verifies their signatures, tickets, and checksums. Type the displayed tag to confirm: the command creates the tag on GitHub if needed, then publishes the ZIP, DMG, and SHA-256 files. It never moves a tag. Press Enter to keep the files without creating a tag or publishing. The command prints their location, along with the notarization records. If a notary wait times out, check the printed submission ID before running again. If an upload fails, the tag may already exist; inspect the release drafts on GitHub before retrying.
3. After publication, update the Home Manager pin separately:

   ```sh
   gh workflow run pin-artifact.yml --repo markfeinstein/yabai --ref main -f tag=v7.1.0
   ```

   If GitHub confirms that the first pin job never acquired a hosted Mac, `runner-recovery.yml` can retry it once on `macos-26`. Pinning verifies published artifacts; it does not build or sign them.

Exercise a notarized build on a prepared Mac before treating it as validated for Accessibility-driven window management or the optional scripting addition.

When migrating from the old Actions release flow, disable the historical `signed-release` and `schedule-nightly` workflows on GitHub before publishing locally. Removing their files from `main` does not erase prior runs or workflow files on old refs. After confirming no other jobs use them, remove the old Actions signing credentials from the release and nightly environments.

The module manages only the user service. It intentionally does not install the optional scripting addition, which requires root access and a separate SIP-aware system configuration.

## Testing

`make test` runs the ordinary, offline behavior suite. `make test-asan` and `make test-tsan` compile and execute the core and runtime-path suites with ASan+UBSan and TSan+UBSan respectively. `make test-arm64` and `make test-architectures` build the thin Apple Silicon core binaries, verify their slices, and execute them natively. `make syntax` checks independently compiled pure modules and public headers. `make analyze` runs the whole-program Clang static analyzer and rejects diagnostics not present in the reviewed baseline. `make man-contract` is generator-independent and checks deterministic source/generated numeric-domain contracts. `make man-check` requires Asciidoctor and performs both the contract check and regeneration-parity comparison. `make test-all` combines the generator-independent offline gates. Build and test outputs are configuration-specific, so one target does not delete another target's artifacts.

For focused core checks, build with `make -C tests core-build`, then run `tests/bin/ordinary/tests --list` or `tests/bin/ordinary/tests --filter <substring>`. Listing and filtering compose; no match fails rather than silently passing. See [development testing](doc/testing.md) for exact argument and exit-status behavior.

`make fuzz-build` builds deterministic ASan+UBSan fuzz-smoke binaries for regex patterns, daemon frames, Mach-O parsing, and native JSONC configuration parsing under `bin/fuzz/`. `make fuzz-smoke` runs a bounded 1,000-input pass for each harness. The harness sources expose the standard `LLVMFuzzerTestOneInput` entry point and can also be linked with libFuzzer when its runtime is installed.

`make private-api-smoke` is an opt-in, read-only **live** WindowServer query check. It needs a logged-in native Mac with an existing visible app window, but no running daemon or scripting addition. It records redacted OS/build/architecture evidence and fails on missing prerequisites or a 15-second probe timeout. The manual prepared-host workflow supports macOS 26 and 27 on native Apple Silicon; it does not provision hosts or treat cross-builds as live evidence. See [development testing](doc/testing.md) for scope, safety, and runner setup.

The live `make integration-hide-on-close` target is deliberately excluded from ordinary, sanitizer, architecture, and pull-request CI. It requires a current `bin/debug/yabai`, a reachable running daemon, `jq`, `swiftc`, UI scripting/Accessibility permission, and a current BSP Space. It opens a persistent anchor and a target window, changes window focus, and uses System Events to click the target close button; cleanup terminates the fixture. The self-hosted workflow enables strict mode, so missing prerequisites are failures. Its bounded integration diagnostic, `yabai -m query --daemon-identity`, reports the responding daemon PID, loaded architecture, and loaded main-image Mach-O UUID so the fixture can match the running image to the freshly built slice. Interactive local callers may explicitly set `YABAI_INTEGRATION_ALLOW_SKIP=1` to skip only unsupported host capabilities; stale binaries, daemon mismatches, unreachable daemons, and invalid layout remain failures. It does not load the scripting addition, alter services, sign, install, or deploy.

## Installation and Configuration

- The [&nearr;&nbsp;upstream&nbsp;yabai&nbsp;wiki][yabai-wiki] covers general installation and uninstallation. For this fork’s configuration and added features, use the [local documentation][yabai-docs] and [examples][yabai-examples]; upstream documentation and releases may differ.
- Native settings, per-Space policy, named layout modes, persistent rules, and global keyboard workflows can be written in `~/.config/yabai/yabai.jsonc`. Version 3 adds application- and focused-window-conditional shortcuts, layout-aware names and raw keycodes, sided/Fn/Hyper modifiers, timed transient input modes, synthetic remapping, typed native actions, in-process yabai commands, and ordered action sequences without skhd or per-action subprocesses. Version 2 layout modes can still be selected with `yabai -m mode --activate <name>` and inspected with `yabai -m mode --query` or `--list`. Validate the file without starting the daemon with `yabai --check-config ~/.config/yabai/yabai.jsonc`. See [native hotkeys](doc/native_hotkeys.md) and the [complete parity example](examples/native-hotkeys.jsonc).
- Run `yabai --doctor` for bounded, read-only `PASS`/`WARN`/`FAIL`/`UNKNOWN` checks of the yabai binary, permissions, SIP requirements, launch agent, configuration readability, and optional scripting addition. It never changes services or system state and returns nonzero only when a check fails.
- Native JSONC loads before `yabairc`. Keep `yabairc` only for runtime overrides, signals, startup actions, or shell logic not represented by typed native configuration. Sample files are in the [&nearr;&nbsp;examples][yabai-examples] directory; the complete JSONC schema and reload behavior are in the [&nearr;&nbsp;documentation][yabai-docs].
- Yabai can own global keyboard shortcuts directly. External hotkey daemons remain optional for workflows outside the native action inventory.

## Requirements and Caveats

Please read the below requirements carefully.
Make sure you fulfil all of them before filing an issue.

|Requirement|Note|
|-:|:-|
|Operating&nbsp;System&nbsp;Apple Silicon|Tahoe 26.0+ and Golden Gate 27.0+ are supported. Intel Macs and macOS 15 or older are not supported.|
|Accessibility&nbsp;API|yabai must be given permission to utilize the Accessibility API and will request access upon launch. The application must be restarted after access has been granted.|
|Screen Recording|yabai must be given Screen Recording permission if and only if you want to enable window animations, and will request access when necessary. The application must be restarted after access has been granted.|
|System&nbsp;Settings&nbsp;(macOS 26.x, 27.x)|In the Desktop & Dock tab, inside the Mission Control pane, the setting "Displays have separate Spaces" must be enabled.|

Please also take note of the following caveats.

|Caveat|Note|
|-:|:-|
|System&nbsp;Integrity&nbsp;Protection (Optional)|System Integrity Protection can be (partially) disabled for yabai to inject a scripting addition into Dock.app for controlling windows with functions that require elevated privileges. This enables control of the window server, which is the sole owner of all window connections, and enables additional features of yabai.|
|Code&nbsp;Signing|When building from source (or installing from HEAD), it is necessary to codesign the binary so it retains its accessibility and automation privileges when updated or rebuilt.|
|Secure&nbsp;Input|macOS suspends global keyboard taps while Secure Input is active (for example, in some password fields). Native shortcuts resume when Secure Input is released; `yabai --doctor` reports the current state.|
|Finder&nbsp;Desktop|Some people disable the Finder Desktop window using an undocumented defaults write command. This breaks focusing of empty spaces and should be avoided when using yabai. To re-activate the Finder Desktop, run: "defaults write com.apple.finder CreateDesktop -bool true".|
|NSDocument-based&nbsp;Applications|Windows that utilize native macOS tabs such as Terminal and Finder, [do not behave correctly when creating tabs](https://github.com/asmvik/yabai/issues/68). Avoid creating tabs in these applications, consider alternatives that do not use NSDocument's tab system, or make these windows float using rules.|
|System&nbsp;Settings&nbsp;(macOS 26.x, 27.x)|In the Desktop & Dock tab, inside the Mission Control pane, the setting "Automatically rearrange Spaces based on most recent use" should be disabled for commands that rely on the ordering of spaces to work reliably.|
|System&nbsp;Settings&nbsp;(macOS 26.x, 27.x)|In the Desktop & Dock tab, inside the Desktop & Stage Manager pane, the setting "Show Items On Desktop" should be enabled for display and space focus commands to work reliably in multi-display configurations.|
|System&nbsp;Settings&nbsp;(macOS 26.x, 27.x)|In the Desktop & Dock tab, inside the Desktop & Stage Manager pane, the setting "Click wallpaper to reveal Desktop" should be set to "Only in Stage Manager" for display and space focus commands to work reliably.|

## License and Attribution

yabai is licensed under the [&nearr;&nbsp;MIT&nbsp;License][yabai-license], a short and simple permissive license with conditions only requiring preservation of copyright and license notices.
Licensed works, modifications, and larger works may be distributed under different terms and without source code.

Thanks to [@fools-mate][gh-fools-mate] for creating a logo and banner for this project and making them available for free.

Thanks to [@dominiklohmann][gh-dominiklohmann] for contributing great documentation, support, and more, for free.

## Disclaimer

Use at your own discretion.
I take no responsibility if anything should happen to your machine while trying to install, test or otherwise use this software in any form.
You acknowledge that you understand the potential risk that may come from disabling [&nearr;&nbsp;System&nbsp;Integrity&nbsp;Protection][external-about-sip] on your system, and I make no recommendation as to whether you should or should not disable System Integrity Protection.

<!-- Project internal links -->
[yabai-license]: LICENSE.txt
[yabai-examples]: examples
[yabai-docs]: doc/yabai.asciidoc

<!-- Links to other GitHub projects/users -->
[gh-skhd]: https://github.com/asmvik/skhd
[gh-fools-mate]: https://github.com/fools-mate
[gh-dominiklohmann]: https://github.com/dominiklohmann

<!-- External links -->
[yabai-wiki]: https://github.com/asmvik/yabai/wiki
[external-about-sip]: https://support.apple.com/en-us/HT204899
