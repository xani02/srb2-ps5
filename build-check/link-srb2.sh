#!/usr/bin/env bash
set -euo pipefail

build=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
cd "$build/../native-app"
sdk="$PWD/.deps/native/ps5-payload-sdk"
export PS5_PAYLOAD_SDK="$sdk"
output="$build"
stub_dir="$sdk/target/lib"
exec > >(tee "$output/title-link.log") 2>&1
pie="$output/srb2-title-pie.elf"
asm="$build/title-optional-hooks.s"
ports="$PWD/.deps/pacbrew/v0.40.2/sysroot/user/homebrew"
libs=(-L"$ports/lib" -lSDL2_mixer -lSDL2 -liconv -lSceSystemService -lSceUserService
      -lScePad -lSceAudioOut -lsamplerate -lSceVideoOut -lSceKeyboard -lSceImeDialog
      -lpng16 -lm -lz -lcurl -lpsl -lssl -lcrypto -lzstd)

"$sdk/bin/prospero-clang" -c "$asm" -o "$output/title-optional-hooks.o"
"$sdk/bin/prospero-clang" -std=c11 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Werror \
    -isystem "$ports/include/SDL2" \
    -c "$build/srb2-ps5-start.c" -o "$output/srb2-ps5-start.o"
"$sdk/bin/prospero-clang" -std=c11 -O2 -Wall -Wextra -Werror \
    -isystem "$ports/include/SDL2" -I src -c "$build/srb2-ps5-video.c" -o "$output/srb2-ps5-video.o"
"$sdk/bin/prospero-clang" -std=c11 -O2 -Wall -Wextra -Werror \
    -c "$build/srb2-ps5-zone.c" -o "$output/srb2-ps5-zone.o"
"$sdk/bin/prospero-clang" -std=gnu11 -O2 -Wall -Wextra -Werror \
    -c "$build/srb2-ps5-dir.c" -o "$output/srb2-ps5-dir.o"
printf "{ local: *; };\n" > "$output/title-symbols.map"
"$sdk/bin/prospero-lld" -T tooling/native/ps5-pie.ld --eh-frame-hdr \
    --version-script "$output/title-symbols.map" --error-limit=0 \
    --wrap=main --wrap=_init_env --wrap=SDL_PollEvent --wrap=I_LocateWad \
    --wrap=I_SetTextInputMode --wrap=FIL_ReadFileOK \
    --wrap=W_VerifyFileMD5 --wrap=SDL_InitSubSystem \
    --wrap=I_StartupSystem --wrap=I_StartupGraphics --wrap=I_ShutdownGraphics --wrap=D_SRB2Main --wrap=I_Error \
    -e _start -o "$pie" build/obj/app_crt.o build/obj/app_cpp_runtime.o \
    "$output/srb2-ps5-start.o" "$output/srb2-ps5-video.o" "$output/srb2-ps5-zone.o" \
    "$output/srb2-ps5-dir.o" "$output/title-optional-hooks.o" "$build/srb2-engine-release.o" \
    --start-group "${libs[@]}" --end-group -L"$sdk/target/lib" \
    --as-needed "$stub_dir"/*.so "$sdk/target/lib/libc.a"

readelf --dyn-syms --wide "$pie" > "$output/title-symbols.txt"
if awk '$7 == "UND" && $5 == "WEAK" { print; found = 1 } END { exit !found }' "$output/title-symbols.txt"; then
    echo "Unexpected weak dynamic imports remain."
    exit 1
fi
build/host/ps5-native-tool link --in "$pie" --out "$output/eboot.elf" \
    --stub-dir "$stub_dir" --module-sdk 0x02000009 \
    --companion-sdk 0x08050001 --file-name eboot.elf
echo "PS5 title ELF created at $output/eboot.elf"
