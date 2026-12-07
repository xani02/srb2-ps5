"""Stage SRB2 2.2.15 and verify every file after writing the exFAT image."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile


BUILD = Path(__file__).resolve().parent
NATIVE = BUILD.parent / "native-app"
CORE_DATA_MD5 = {
    "srb2.pk3": "3182ce524acc2072ddaa81acf4b6a9aa",
    "zones.pk3": "88ff4c300851ccdb0406698eadd89907",
    "characters.pk3": "5c5936b8a690e007c0939bd0785a41fb",
}


def stage_title(stage, game_data, title_id, title_name):
    system = stage / "sce_sys"
    system.mkdir()
    modules = stage / "sce_module"
    modules.mkdir()
    assets = stage / "assets"
    assets.mkdir()

    param = json.loads((NATIVE / "sce_sys/param.json").read_text())
    param.update(
        titleId=title_id,
        conceptId=title_id[4:],
        contentId=f"UP9000-{title_id}_00-SRB2PS5000000001",
        contentVersion="02.002.033",
        masterVersion="02.02",
    )
    param["localizedParameters"]["en-US"]["titleName"] = title_name
    (system / "param.json").write_text(json.dumps(param, indent=2) + "\n")
    shutil.copyfile(NATIVE / "sce_sys/icon0.png", system / "icon0.png")
    subprocess.run(["bash", NATIVE / "tools/validate-assets.sh", system], check=True)

    runtime = NATIVE / "runtime"
    subprocess.run(["sha256sum", "--check", "--strict", "libc.prx.sha256"],
                   cwd=runtime, check=True)
    shutil.copyfile(runtime / "libc.prx", modules / "libc.prx")
    tool = NATIVE / "build/host/ps5-native-tool"
    subprocess.run([tool, "self", "--sign", "--in", BUILD / "eboot.elf",
                    "--out", stage / "eboot.bin", "--magic", "0x1D3D154F"], check=True)
    for binary in (stage / "eboot.bin", modules / "libc.prx"):
        subprocess.run([tool, "self", "--inspect", "--file", binary], check=True)

    with zipfile.ZipFile(game_data) as archive:
        for name in (*CORE_DATA_MD5, "music.pk3", "LICENSE.txt", "LICENSE-3RD-PARTY.txt"):
            with archive.open(name) as source, (assets / name).open("wb") as target:
                shutil.copyfileobj(source, target)

    for name, expected in CORE_DATA_MD5.items():
        with (assets / name).open("rb") as stream:
            actual = hashlib.file_digest(stream, "md5").hexdigest()
        if actual != expected:
            raise ValueError(f"{name} does not match SRB2 2.2.15")
    for package in assets.glob("*.pk3"):
        with zipfile.ZipFile(package) as pk3:
            bad_member = pk3.testzip()
            if bad_member is not None:
                raise ValueError(f"Failed CRC check for {package.name}/{bad_member}")


def main(game_data):
    sys.path.insert(0, str(BUILD.parent / "vendor/MkPFS-exfat"))
    from mkpfs.exfat import ExfatReader
    from mkpfs.exfat_writer import write_exfat_image

    title_id, title_name = "PPSA99233", "SRB2 2.2.15"
    destination = BUILD.parent / "dist"
    output = destination / f"{title_id}.exfat"
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="srb2-", dir=output.parent) as scratch:
        scratch = Path(scratch)
        stage = scratch / title_id
        stage.mkdir()
        stage_title(stage, game_data, title_id, title_name)
        image = write_exfat_image(stage, scratch / output.name, cluster_size=64 * 1024)

        files = {path.relative_to(stage).as_posix() for path in stage.rglob("*") if path.is_file()}
        with image.open("rb") as stream:
            reader = ExfatReader(stream)
            entries = list(reader.iter_files())
            if reader.geometry.cluster_size != 64 * 1024:
                raise ValueError("Unexpected exFAT cluster size")
            if len(entries) != len(files) or {entry.rel_path for entry in entries} != files:
                raise ValueError("exFAT image contents differ from the staging folder")
            for entry in entries:
                recovered = hashlib.sha256()
                for chunk in reader.read_file(entry):
                    recovered.update(chunk)
                with (stage / entry.rel_path).open("rb") as original:
                    if recovered.digest() != hashlib.file_digest(original, "sha256").digest():
                        raise ValueError(f"exFAT read-back differs for {entry.rel_path}")

        image.replace(output)
    print(f"Verified {len(files)} files in {output}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_data", type=Path)
    args = parser.parse_args()
    main(args.game_data)
