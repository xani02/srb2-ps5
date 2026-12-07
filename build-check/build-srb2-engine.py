"""Compile the SRB2 software renderer and engine for PS5."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess


BUILD = Path(__file__).resolve().parent
NATIVE = BUILD.parent / "native-app"
SDK = NATIVE / ".deps/native/ps5-payload-sdk"
PORTS = NATIVE / ".deps/pacbrew/v0.40.2/sysroot/user/homebrew"


def build_engine(jobs):
    source_dir = BUILD.parent / "srb2/src"
    object_dir = BUILD / "release-engine"

    flags = [
        "-std=gnu11", "-O3", "-DNDEBUG", "-fwrapv", "-fno-strict-aliasing",
        "-DHAVE_SDL", "-DDIRECTFULLSCREEN", "-DHAVE_MIXER", "-DSOUND=SOUND_MIXER",
        "-DHAVE_THREADS", "-DHAVE_PNG", "-DHAVE_ZLIB", "-DHAVE_CURL",
        "-DUNIXCOMMON", "-DNOEXECINFO", "-DNOMUMBLE", "-DSRB2_PS5",
        "-DSRB2_PS5_ARCHIVES", "-DHAVE_MEMCPY",
        "-I", source_dir, "-I", source_dir / "blua", "-I", BUILD,
        "-I", PORTS / "include", "-I", PORTS / "include/SDL2",
    ]
    compiler = SDK / "bin/prospero-clang"
    env = dict(os.environ, PS5_PAYLOAD_SDK=str(SDK))
    objects = [Path(name) for name in (BUILD / "engine-objects.txt").read_text().splitlines()]
    allocators = {
        Path("z_zone.o"): ("-Dmalloc=srb2_zone_malloc", "-Dfree=srb2_zone_free"),
        Path("sdl/i_video.o"): ("-Dcalloc=srb2_zone_calloc", "-Dfree=srb2_zone_free"),
    }

    def compile_object(object_name):
        target = object_dir / object_name
        target.parent.mkdir(parents=True, exist_ok=True)
        log = target.with_suffix(".log")
        with log.open("w") as stream:
            command = [compiler, *flags, *allocators.get(object_name, ()),
                       "-c", source_dir / object_name.with_suffix(".c"), "-o", target]
            result = subprocess.run(command, env=env, stdout=stream, stderr=subprocess.STDOUT)
        if result.returncode:
            target.unlink(missing_ok=True)
            return f"{object_name}: {log}"
        return None

    print(f"Compiling {len(objects)} SRB2 files with -O3 -DNDEBUG.", flush=True)
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        failures = [failure for failure in pool.map(compile_object, objects) if failure]
    if failures:
        raise SystemExit("\n".join(failures))

    subprocess.run([SDK / "bin/prospero-lld", "-r", "-o", BUILD / "srb2-engine-release.o",
                    *(object_dir / name for name in objects)], check=True)
    print(f"{len(objects)}/{len(objects)} optimized objects compiled and linked.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 1))
    args = parser.parse_args()
    build_engine(args.jobs)
