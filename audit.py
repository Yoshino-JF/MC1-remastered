"""Fingerprint the matched pair before inspecting it. No extraction or guest execution."""
import argparse
from collections import Counter
import hashlib
import io
import json
from pathlib import Path
import subprocess
import zipfile

BASE = Path(__file__).resolve().parent
STEM = "Modern-Combat-Sandstorm-HD"
SHA = {
    "apk": "e45c3d2d314eaaecc26596cc126ad741951f38b3a9f3b741bd2c790561696506",
    "zip": "c415f6fb90ebd8121d6c2cfeaf3701306edaca1cccce17b22196a82bbc73e93e",
    "so": "0ee8377da84d7844a2eac3669d00250b990a1cc6eb4b7ec2addd579dc87a4d7c",
}


def verify(file, kind):
    if hashlib.file_digest(file, 'sha256').hexdigest() != SHA[kind]:
        raise ValueError(f"unexpected {kind} build or incomplete download")
    file.seek(0)


def inspect_data(z):
    bad = z.testzip()
    if bad:
        raise ValueError(f"bad CRC: {bad}")
    root, = (p[:-len("data_common.pak")] for p in z.namelist()
             if p.split("/")[-1] == "data_common.pak")
    counts = {}
    textures = Counter()
    for key in "characters common effects objects scenes skybox vehicles weapons sfx".split():
        name = "sfx.pak" if key == "sfx" else f"data_{key}.pak"
        with zipfile.ZipFile(io.BytesIO(z.read(root + name))) as pak:
            counts[name] = len(pak.infolist())
            if not counts[name] or pak.testzip():
                raise ValueError(f"empty or damaged: {name}")
            if key == "common":
                pak.getinfo("data/menus/HUD1.array")
            for info in pak.infolist():
                if info.filename.lower().endswith(".tga"):
                    with pak.open(info) as stream:
                        header = stream.read(60)
                    if header[:8] != b"BTEXpvr\0" or header[52:56] != b"PVR!":
                        raise ValueError(f"unknown texture header in {name}")
                    bits = int.from_bytes(header[32:36], "little")
                    textures[f"0x{header[24]:02x}_{bits}bpp"] += 1
    for name in ("mainmenu.swf", "LOGO.mp4", "HUD.swf", "oconf.bar",
                 "gll_font.pak", "gll_res.pak", "gll_str.pak"):
        if not z.getinfo(root + name).file_size:
            raise ValueError(name)
    return dict(prefix=root, nested=counts, btex_pvr=textures, loose_ogg=sum(
        p.startswith(root+"sfx/") and p.endswith(".ogg") for p in z.namelist()))


def audit(directory):
    with (directory / (STEM+".apk")).open("rb") as apk, (directory / (STEM+".zip")).open("rb") as data:
        verify(apk, "apk")
        verify(data, "zip")
        with zipfile.ZipFile(apk) as z, zipfile.ZipFile(data) as cache:
            if z.testzip():
                raise ValueError("APK CRC mismatch")
            lib = z.read("lib/armeabi/libsandstorm.so")
            verify(io.BytesIO(lib), "so")
            report = inspect_data(cache)
    result = subprocess.run([BASE/"out"/"check.exe"], input=lib, stdout=subprocess.PIPE, check=True)
    link = result.stdout.decode().strip()
    if not link.startswith("libsandstorm.so ") or " host=276 " not in link:
        raise ValueError(link)
    return dict(sha256=SHA, data=report, link=link, guest_executed=False)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path, nargs="?", default=BASE.parent/"资源"/"MC1-3.4.2")
    print(json.dumps(audit(parser.parse_args().directory), indent=2))
