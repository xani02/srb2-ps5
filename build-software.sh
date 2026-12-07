#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    printf 'Usage: %s /path/to/SRB2-v2215-Full.zip\n' "$0" >&2
    exit 2
fi
game_data=$(realpath -- "$1")
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
native="$root/native-app"
cd "$root"

bash "$native/tools/setup-native-dependencies.sh"
bash "$native/tools/setup-pacbrew-dependencies.sh" --all
bash "$native/tools/rebuild-libc.sh"
mkdir -p "$native/build/host" "$native/build/obj"
cp "$native/build/runtime-shim/ps5-native-tool" "$native/build/host/ps5-native-tool"

export PS5_PAYLOAD_SDK="$native/.deps/native/ps5-payload-sdk"
for unit in app_crt app_cpp_runtime; do
    sh "$native/tooling/prospero-clang18" -std=c++20 -O2 -Wall -Wextra \
        -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections \
        -c "$native/tooling/native/$unit.cpp" -o "$native/build/obj/$unit.o"
done

python3 build-check/build-srb2-engine.py
bash build-check/link-srb2.sh
python3 build-check/package-srb2.py "$game_data"
