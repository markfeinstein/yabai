{
  home-manager,
  lib,
  pkgs,
  yabaiModule,
}:
let
  nightlyPin = builtins.fromJSON (builtins.readFile ../nightly.json);
  releasePin = builtins.fromJSON (builtins.readFile ../release.json);
  mkHome =
    extraModule:
    home-manager.lib.homeManagerConfiguration {
      inherit pkgs;
      modules = [
        yabaiModule
        {
          home = {
            username = "yabai-test";
            homeDirectory = "/Users/yabai-test";
            stateVersion = "26.05";
            enableNixpkgsReleaseCheck = false;
          };
          programs.yabai = {
            enable = true;
            service.enable = lib.mkDefault false;
            settings = {
              version = 3;
              config.layout = "bsp";
            };
          };
        }
        extraModule
      ];
    };

  head = mkHome { };

  commit = mkHome {
    programs.yabai.install = {
      source = "commit";
      commit = {
        rev = "8955858e10ec6bb04ec4bd8c17a443e94c02b200";
        hash = lib.fakeHash;
        version = "0.0.1-nightly.test";
      };
    };
  };

  nightly = mkHome {
    programs.yabai.install = {
      source = "nightly";
      nightly = {
        url = "https://example.invalid/yabai-nightly.zip";
        hash = lib.fakeHash;
        version = "0.0.1-nightly.20261108.test";
      };
    };
  };

  release = mkHome {
    programs.yabai.install = {
      source = "release";
      release = {
        url = "https://example.invalid/Yabai-v0.0.1.zip";
        hash = lib.fakeHash;
        version = "0.0.1";
        appPath = "dist/Yabai.app";
      };
    };
  };

  pinnedNightly =
    if nightlyPin.tag == null then
      null
    else
      mkHome {
        programs.yabai.install.source = "nightly";
      };

  pinnedRelease = mkHome {
    programs.yabai.install.source = "release";
  };

  headPackage = head.config.programs.yabai.finalPackage;
  commitPackage = commit.config.programs.yabai.finalPackage;
  nightlyPackage = nightly.config.programs.yabai.finalPackage;
  releasePackage = release.config.programs.yabai.finalPackage;
  pinnedNightlyPackage =
    if pinnedNightly == null then null else pinnedNightly.config.programs.yabai.finalPackage;
  pinnedReleasePackage = pinnedRelease.config.programs.yabai.finalPackage;

  stableExecutable = "/Users/yabai-test/Applications/Home Manager Apps/Yabai.app/Contents/MacOS/yabai";
  stableService = mkHome {
    programs.yabai.service = {
      enable = true;
      executable = stableExecutable;
    };
  };

  locallySignedHead = mkHome {
    programs.yabai = {
      settings = lib.mkForce null;
      install.localSigning = {
        bundleIdentifier = "com.example.yabai.local-development";
        identity = "Developer ID Application: Example (TEAMID1234)";
        teamIdentifier = "TEAMID1234";
      };
      service = {
        enable = true;
        executable = stableExecutable;
      };
    };
  };
  locallySignedActivation = locallySignedHead.config.home.activation.yabaiService.data;

  ensuredSpaces = mkHome {
    programs.yabai = {
      service = {
        enable = true;
        executable = stableExecutable;
      };
      spaces.ensureCount = 9;
    };
  };
  ensureSpacesActivation = ensuredSpaces.config.home.activation.yabaiEnsureSpaces.data;
  ensureSpacesScript = pkgs.writeText "yabai-ensure-spaces" ensureSpacesActivation;

  invalidRelativeExecutable = mkHome {
    programs.yabai.service.executable = "Applications/Yabai.app/Contents/MacOS/yabai";
  };

  invalidCommit = mkHome {
    programs.yabai.install.source = "commit";
  };

  invalidNightly = mkHome {
    programs.yabai.install = {
      source = "nightly";
      nightly = {
        url = null;
        hash = null;
        version = null;
      };
    };
  };

  invalidSettingsFile = mkHome {
    programs.yabai.settingsFile = pkgs.writeText "yabai-settings.jsonc" "{}";
  };

  invalidEnsureSpaces = mkHome {
    programs.yabai.spaces.ensureCount = 9;
  };

  invalidLocalSigningPair = mkHome {
    programs.yabai.install.localSigning.identity = "Developer ID Application: Example (TEAMID1234)";
  };

  invalidReleaseLocalSigning = mkHome {
    programs.yabai.install = {
      source = "release";
      localSigning = {
        bundleIdentifier = "com.example.yabai.local-development";
        identity = "Developer ID Application: Example (TEAMID1234)";
        teamIdentifier = "TEAMID1234";
      };
    };
  };

  invalidStoreLocalSigning = mkHome {
    programs.yabai = {
      install.localSigning = {
        bundleIdentifier = "com.example.yabai.local-development";
        identity = "Developer ID Application: Example (TEAMID1234)";
        teamIdentifier = "TEAMID1234";
      };
      service.enable = true;
    };
  };

  invalidSharedLocalSigningIdentifier = mkHome {
    programs.yabai = {
      install.localSigning = {
        bundleIdentifier = "com.markfeinstein.yabai.development";
        identity = "Developer ID Application: Example (TEAMID1234)";
        teamIdentifier = "TEAMID1234";
      };
      service = {
        enable = true;
        executable = stableExecutable;
      };
    };
  };
in
assert head.config.programs.yabai.install.source == "head";
assert head.config.programs.yabai.settings.version == 3;
assert headPackage.installSource == "source";
assert headPackage.bundleIdentifier == "com.markfeinstein.yabai.development";
assert commitPackage.installSource == "source";
assert commitPackage.bundleIdentifier == "com.markfeinstein.yabai.development";
assert commitPackage.version == "0.0.1-nightly.test";
assert nightlyPackage.installSource == "nightly";
assert nightlyPackage.version == "0.0.1-nightly.20261108.test";
assert head.config.programs.yabai.install.nightly.hash == nightlyPin.hash;
assert head.config.programs.yabai.install.nightly.version == nightlyPin.version;
assert
  head.config.programs.yabai.install.nightly.url == (
    if nightlyPin.tag == null then
      null
    else
      "https://github.com/markfeinstein/yabai/releases/download/${nightlyPin.tag}/Yabai-${nightlyPin.tag}.zip"
  );
assert nightlyPin.tag == null || pinnedNightlyPackage.installSource == "nightly";
assert nightlyPin.tag == null || pinnedNightlyPackage.version == nightlyPin.version;
assert releasePackage.installSource == "release";
assert releasePackage.version == "0.0.1";
assert releasePackage.signingIdentifier == "com.markfeinstein.yabai";
assert releasePackage.teamIdentifier == "GYXXG6S7KM";
assert pinnedReleasePackage.installSource == "release";
assert pinnedReleasePackage.version == releasePin.version;
assert
  pinnedRelease.config.programs.yabai.install.release.url
  == "https://github.com/markfeinstein/yabai/releases/download/v${releasePin.version}/Yabai-v${releasePin.version}.zip";
assert pinnedRelease.config.programs.yabai.install.release.hash == releasePin.hash;
assert stableService.config.programs.yabai.service.finalExecutable == stableExecutable;
assert lib.hasInfix stableExecutable stableService.config.home.activation.yabaiService.data;
assert locallySignedHead.config.programs.yabai.install.localSigning.teamIdentifier == "TEAMID1234";
assert
  locallySignedHead.config.programs.yabai.install.localSigning.bundleIdentifier
  == "com.example.yabai.local-development";
assert lib.hasInfix "Developer ID Application: Example (TEAMID1234)" locallySignedActivation;
assert lib.hasInfix "com.example.yabai.local-development" locallySignedActivation;
assert lib.hasInfix "/usr/libexec/PlistBuddy" locallySignedActivation;
assert lib.hasInfix "certificate leaf[subject.OU]" locallySignedActivation;
assert lib.hasInfix "/usr/bin/codesign --force --sign" locallySignedActivation;
assert lib.hasInfix "--options runtime --timestamp=none" locallySignedActivation;
assert
  lib.hasInfix
    (builtins.unsafeDiscardStringContext ''--entitlements ${../../assets/yabai.entitlements} "$service_application"'')
    locallySignedActivation;
assert lib.hasInfix "-extract NSAppleEventsUsageDescription raw -expect string" locallySignedActivation;
assert lib.hasInfix "-display --entitlements - --xml \"$service_executable\"" locallySignedActivation;
assert lib.hasInfix "|| ! has_automation_entitlement; then" locallySignedActivation;
assert lib.hasInfix "if ! has_automation_entitlement; then" locallySignedActivation;
assert ensuredSpaces.config.programs.yabai.spaces.ensureCount == 9;
assert lib.hasInfix "query --spaces is-native-fullscreen" ensureSpacesActivation;
assert lib.hasInfix "space --create" ensureSpacesActivation;
assert lib.hasInfix "config reload" ensureSpacesActivation;
assert lib.hasInfix "is-native-fullscreen" ensureSpacesActivation;
assert toString head.config.xdg.configFile."yabai/yabai.jsonc".source != "";
assert !(builtins.tryEval invalidRelativeExecutable.activationPackage.drvPath).success;
assert !(builtins.tryEval invalidCommit.activationPackage.drvPath).success;
assert !(builtins.tryEval invalidNightly.activationPackage.drvPath).success;
assert !(builtins.tryEval invalidSettingsFile.activationPackage.drvPath).success;
assert !(builtins.tryEval invalidEnsureSpaces.activationPackage.drvPath).success;
assert !(builtins.tryEval invalidLocalSigningPair.activationPackage.drvPath).success;
assert !(builtins.tryEval invalidReleaseLocalSigning.activationPackage.drvPath).success;
assert !(builtins.tryEval invalidStoreLocalSigning.activationPackage.drvPath).success;
assert !(builtins.tryEval invalidSharedLocalSigningIdentifier.activationPackage.drvPath).success;
pkgs.runCommand "yabai-home-manager-module-eval" { } ''
  fixture=$TMPDIR/yabai-spaces
  mkdir -p "$fixture"
  state="$fixture/count"
  reload="$fixture/reloaded"
  mock="$fixture/yabai"

  cat > "$mock" <<'SH'
  #!${pkgs.bash}/bin/bash
  set -euo pipefail
  state="''${YABAI_SPACE_TEST_STATE:?}"
  reload="''${YABAI_SPACE_TEST_RELOAD:?}"
  case "$*" in
    '-m query --spaces is-native-fullscreen')
      count=$(cat "$state")
      # A fullscreen Space must never satisfy the ordinary Desktop count.
      printf '[{"is-native-fullscreen":true}'
      i=1
      while [ "$i" -le "$count" ]; do
        printf ',{"is-native-fullscreen":false}'
        i=$((i + 1))
      done
      printf ']\n'
      ;;
    '-m space --create')
      count=$(cat "$state")
      printf '%s\n' "$((count + 1))" > "$state"
      ;;
    '-m config reload')
      touch "$reload"
      ;;
    *) exit 64 ;;
  esac
  SH
  chmod +x "$mock"

  activation="$fixture/activation"
  {
    printf '#!${pkgs.bash}/bin/bash\nset -euo pipefail\nerrorEcho() { printf "%%s\\n" "$*" >&2; }\n'
    sed "1s|^service_executable=.*$|service_executable='$mock'|" ${ensureSpacesScript}
  } > "$activation"
  chmod +x "$activation"
  ${pkgs.bash}/bin/bash -n "$activation"

  printf '6\n' > "$state"
  YABAI_SPACE_TEST_STATE="$state" YABAI_SPACE_TEST_RELOAD="$reload" "$activation"
  test "$(cat "$state")" = 9
  test -f "$reload"

  rm -f "$reload"
  printf '10\n' > "$state"
  YABAI_SPACE_TEST_STATE="$state" YABAI_SPACE_TEST_RELOAD="$reload" "$activation"
  test "$(cat "$state")" = 10
  test ! -e "$reload"

  # Exercise the generated service activation without touching any real app,
  # signing tool, keychain, or LaunchAgent.
  fixture="$TMPDIR/yabai-local-signing"
  mkdir -p "$fixture/Yabai.app/Contents/MacOS" "$fixture/state"
  touch "$fixture/Yabai.app/Contents/Info.plist" "$fixture/Yabai.app/Contents/MacOS/yabai"
  chmod +x "$fixture/Yabai.app/Contents/MacOS/yabai"
  printf 'desired plist\n' > "$fixture/desired.plist"
  printf 'stable trigger\n' > "$fixture/desired-trigger"
  printf 'com.example.yabai.local-development\n' > "$fixture/bundle-identifier"
  cp "$fixture/desired.plist" "$fixture/agent.plist"
  cp "$fixture/desired.plist" "$fixture/state/applied.plist"
  cp "$fixture/desired-trigger" "$fixture/state/applied-trigger"

  activation="$fixture/activation"
  {
    printf '#!${pkgs.bash}/bin/bash\n'
    cat <<'SH'
  set -euo pipefail
  fixture=$1
  run() { if [ -z "''${DRY_RUN:-}" ]; then "$@"; fi; }
  errorEcho() { printf '%s\n' "$*" >&2; }
  mock_security() { printf '1) MOCK_ID "%s"\n' "$local_signing_identity"; }
  mock_plistbuddy() {
    case "$2" in
      'Print :CFBundleIdentifier') cat "$fixture/bundle-identifier" ;;
      "Set :CFBundleIdentifier $local_signing_identifier")
        test ! -e "$applied_trigger"
        echo set-identifier >> "$fixture/events"
        printf '%s\n' "$local_signing_identifier" > "$fixture/bundle-identifier"
        ;;
      *) return 64 ;;
    esac
  }
  mock_plutil() {
    case "$*" in
      '-extract NSAppleEventsUsageDescription raw -expect string '*) echo 'Test Apple Events purpose' ;;
      '-convert json -o - -') cat ;;
      '-convert json -o - '*) echo '{"com.apple.security.automation.apple-events":true}' ;;
      *) return 64 ;;
    esac
  }
  mock_codesign() {
    case "$1" in
      --force)
        test ! -e "$applied_trigger"
        echo sign >> "$fixture/events"
        if [ "''${MOCK_SIGNING_MISSING_ENTITLEMENT:-0}" -eq 0 ]; then
          printf '%s\n' "$required_entitlements" > "$fixture/signed-entitlements"
        fi
        ;;
      --verify)
        case "$*" in
          *--deep*--verbose=4*) echo verify-bundle >> "$fixture/events" ;;
          *--verbose=4*) echo verify-executable >> "$fixture/events" ;;
        esac
        ;;
      --display) cat "$fixture/signed-entitlements" ;;
      *) return 64 ;;
    esac
  }
  mock_lsregister() { echo register >> "$fixture/events"; }
  mock_launchctl() {
    case "$1" in
      print|enable) ;;
      kickstart) test "$*" = "kickstart -k $service_target"; echo kickstart >> "$fixture/events" ;;
      bootout|bootstrap) echo "$1" >> "$fixture/events" ;;
      *) return 64 ;;
    esac
  }
  SH
    sed \
      -e 's|^desired_plist=.*$|desired_plist="$fixture/desired.plist"|' \
      -e 's|^desired_trigger=.*$|desired_trigger="$fixture/desired-trigger"|' \
      -e 's|^service_executable=.*$|service_executable="$fixture/Yabai.app/Contents/MacOS/yabai"|' \
      -e 's|^service_application=.*$|service_application="$fixture/Yabai.app"|' \
      -e 's|^destination=.*$|destination="$fixture/agent.plist"|' \
      -e 's|^state_directory=.*$|state_directory="$fixture/state"|' \
      -e 's|/usr/bin/security|mock_security|g' \
      -e 's|/usr/libexec/PlistBuddy|mock_plistbuddy|g' \
      -e 's|/usr/bin/plutil|mock_plutil|g' \
      -e 's|/usr/bin/codesign|mock_codesign|g' \
      -e 's|/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister|mock_lsregister|g' \
      -e 's|/bin/launchctl|mock_launchctl|g' <<'ACTIVATION'
  ${builtins.unsafeDiscardStringContext locallySignedActivation}
  ACTIVATION
  } > "$activation"
  if grep -Eq '/(launchctl|codesign|security|PlistBuddy|plutil|lsregister)([[:space:]]|$)|/Users/yabai-test' "$activation"; then
    echo 'Refusing to run the activation fixture with unmocked commands or paths.' >&2
    exit 1
  fi
  chmod +x "$activation"
  ${pkgs.bash}/bin/bash -n "$activation"

  expect_signing_events() {
    local description=$1 event
    shift
    if ! diff -u <(for event; do printf '%s\n' "$event"; done) "$fixture/events"; then
      echo "FAIL: $description" >&2
      exit 1
    fi
    echo "PASS: $description"
    : > "$fixture/events"
  }

  : > "$fixture/events"
  printf '{"com.apple.security.automation.apple-events":true}\n' > "$fixture/signed-entitlements"
  "$activation" "$fixture"
  expect_signing_events 'unchanged valid signature does not restart the loaded agent'

  printf '{}\n' > "$fixture/signed-entitlements"
  "$activation" "$fixture"
  expect_signing_events 'verified repair restarts the loaded agent once with unchanged plist and trigger' \
    sign verify-executable verify-bundle register kickstart
  "$activation" "$fixture"
  expect_signing_events 'activation after repair does not restart again'

  printf '{}\n' > "$fixture/signed-entitlements"
  DRY_RUN=1 "$activation" "$fixture" > "$fixture/dry-run"
  grep -F 'Would sign the copied yabai development application' "$fixture/dry-run"
  cmp "$fixture/desired-trigger" "$fixture/state/applied-trigger"
  expect_signing_events 'dry-run repair leaves the applied trigger intact without signing or restarting'

  printf 'divergent plist\n' > "$fixture/agent.plist"
  if "$activation" "$fixture" > "$fixture/error" 2>&1; then
    echo 'Expected activation to refuse to replace the modified LaunchAgent.' >&2
    exit 1
  fi
  grep -F 'The Home Manager yabai LaunchAgent was modified outside Home Manager.' "$fixture/error"
  expect_signing_events 'verified repair followed by a plist ownership abort does not restart the agent' \
    sign verify-executable verify-bundle register

  cp "$fixture/state/applied.plist" "$fixture/agent.plist"
  "$activation" "$fixture"
  expect_signing_events 'retry after restoring the plist restarts once without re-signing' kickstart
  cmp "$fixture/desired-trigger" "$fixture/state/applied-trigger"
  "$activation" "$fixture"
  expect_signing_events 'activation after the successful retry does not restart again'

  printf 'new trigger\n' > "$fixture/desired-trigger"
  "$activation" "$fixture"
  expect_signing_events 'a changed trigger still restarts the loaded agent without re-signing' kickstart

  printf 'com.example.yabai.previous\n' > "$fixture/bundle-identifier"
  printf 'previous plist\n' > "$fixture/agent.plist"
  cp "$fixture/agent.plist" "$fixture/state/applied.plist"
  "$activation" "$fixture"
  expect_signing_events 'identifier repair during a plist reload does not kickstart the bootstrapped agent' \
    set-identifier sign verify-executable verify-bundle register bootout bootstrap

  printf '{}\n' > "$fixture/signed-entitlements"
  if MOCK_SIGNING_MISSING_ENTITLEMENT=1 "$activation" "$fixture" > "$fixture/error" 2>&1; then
    echo 'Expected activation to fail when re-signing did not fix the entitlement.' >&2
    exit 1
  fi
  grep -F 'Local yabai signing did not produce the expected Apple Events entitlement.' "$fixture/error"
  expect_signing_events 'failed repair does not register or restart the loaded agent' \
    sign verify-executable verify-bundle

  touch "$out"
''
