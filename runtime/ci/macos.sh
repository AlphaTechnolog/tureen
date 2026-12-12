#!/usr/bin/env bash
# Build the macOS release binaries and unsigned (or explicitly signed) app and
# DMG artifacts. The staging CLI trusts a throwaway minisign key that is never
# shipped; the release `tureen` keeps the normal, empty trust list.
#
# Optional secrets:
#   MACOS_SIGN_IDENTITY   "Developer ID Application: ..." already in a keychain
#   MACOS_NOTARY_PROFILE  notarytool keychain profile created by
#                         `xcrun notarytool store-credentials`
# Without them the artifacts are unsigned and Gatekeeper is UNVERIFIED.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
src=$(cd "$here/.." && pwd)
work=${WORK:?missing build directory}
mkdir -p "$work/results" "$work/release"

# release_outputs.sh validates SBOMs with jsonschema; pin it through the same
# hashed requirements file the MCP checks use.
python3 -m pip install --disable-pip-version-check --only-binary=:all: --require-hashes \
  --target "$work/pylib" -r "$here/mcp-requirements.txt"
export PYTHONPATH="$work/pylib${PYTHONPATH:+:$PYTHONPATH}"

echo "== release build" >&2
cmake -S "$src" -B "$work/build" -DCMAKE_BUILD_TYPE=Release
cmake --build "$work/build" -j 4
ctest --test-dir "$work/build" --output-on-failure | tee "$work/results/tests-release.txt"
"$work/build/test_modules" | tee "$work/results/tests-modules.txt"
cp "$work/build/tureen" "$work/build/tureen-runtime" "$work/release/"

echo "== staging origin with a throwaway key" >&2
if [[ ! -x "$work/minisign/minisign" ]]; then
  curl -fsSL --retry 2 -o "$work/minisign.zip" \
    https://github.com/jedisct1/minisign/releases/download/0.12/minisign-0.12-macos.zip
  echo "89000b19535765f9cffc65a65d64a820f433ef6db8020667f7570e06bf6aac63  $work/minisign.zip" |
    shasum -a 256 -c -
  mkdir -p "$work/minisign"
  unzip -o -q "$work/minisign.zip" -d "$work/minisign"
  chmod +x "$work/minisign/minisign"
fi
mkdir -p "$work/keys"
rm -f "$work/keys/pub" "$work/keys/sec"
"$work/minisign/minisign" -G -W -p "$work/keys/pub" -s "$work/keys/sec"
cmake -S "$src" -B "$work/build-stage" -DCMAKE_BUILD_TYPE=Release -DTUREEN_TESTS=OFF \
  -DTUREEN_TRUSTED_KEYS="$(sed -n 2p "$work/keys/pub")"
cmake --build "$work/build-stage" -j 4 --target tureen tureen-release

echo "== app and dmg" >&2
args=(--tureen "$work/build-stage/tureen" --release "$work/build-stage/tureen-release"
      --runtime "$work/build/tureen-runtime" --src "$src" --work "$work/macos"
      --minisign "$work/minisign/minisign" --keys "$work/keys")
if [[ -n ${MACOS_SIGN_IDENTITY:-} ]]; then
  args+=(--codesign "$MACOS_SIGN_IDENTITY")
else
  echo "note: MACOS_SIGN_IDENTITY is not set; the app and dmg are unsigned" >&2
fi
if [[ -n ${MACOS_NOTARY_PROFILE:-} ]]; then
  if [[ -z ${MACOS_SIGN_IDENTITY:-} ]]; then
    echo "MACOS_NOTARY_PROFILE requires MACOS_SIGN_IDENTITY" >&2
    exit 2
  fi
  args+=(--notarize "$MACOS_NOTARY_PROFILE")
else
  echo "note: MACOS_NOTARY_PROFILE is not set; notarization and Gatekeeper are UNVERIFIED" >&2
fi
python3 "$here/macos_package.py" "${args[@]}"
