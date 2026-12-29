"""Check the shipped overlay against the original archive, including unchanged credits."""
from io import BytesIO
from pathlib import Path
import struct
import sys
import zipfile
from pack import HERE, read_table, translate, ACTORS, actor_names, actor_records, NAMES
from fontTools.ttLib import TTFont

def unpack(raw,patch):
    source=BytesIO(patch)
    size,total=struct.unpack(">II",source.read(8))
    if size!=len(raw) or not 0<total<=size+1048576: raise ValueError("Overlay size")
    data=bytearray()
    while len(data)<total:
        pos,n=struct.unpack(">iI",source.read(8))
        if pos < -1 or not n or n>total-len(data): raise ValueError("Invalid span")
        part=source.read(n) if pos==-1 else raw[pos:pos+n]
        if len(part)!=n: raise ValueError("Truncated span")
        data+=part
    if source.read(1): raise ValueError("Trailing data")
    return bytes(data)

def check_scenes(raw,patch):
    changes=0
    with zipfile.ZipFile(BytesIO(raw)) as src, zipfile.ZipFile(BytesIO(unpack(raw,patch))) as dst:
        if src.namelist()!=dst.namelist() or dst.testzip():
            raise ValueError("Scene archive directory or CRC")
        for name in src.namelist():
            original=src.read(name)
            updated=dst.read(name)
            if original==updated: continue
            if not name.endswith('.gmap') or actor_names(original,scene=True)!=updated:
                raise ValueError(name)
            for a,b in zip(actor_records(original),actor_records(updated),strict=True):
                if a==b: continue
                length,=struct.unpack_from('>I',a,4)
                if a[:8+length]!=b[:8+length]: raise ValueError("Scene ID: "+name)
                changes+=1
    if changes!=47: raise ValueError("Scene name count")

def verify(apk, source):
    with zipfile.ZipFile(source) as archive:
        raw = archive.read("sandstorm/sandstorm/data_common.pak")
        scenes = archive.read("sandstorm/sandstorm/data_scenes.pak")
    with zipfile.ZipFile(apk) as package:
        patch = package.read("assets/zh.bin")
        check_scenes(scenes,package.read("assets/zh-scenes.bin"))
        glyphs = TTFont(BytesIO(package.read("assets/zh.ttf"))).getBestCmap()
    table = read_table(HERE / "zh.tsv")
    name = "text.EN.lang"
    with zipfile.ZipFile(BytesIO(raw)) as src, zipfile.ZipFile(BytesIO(unpack(raw,patch))) as dst:
        if src.namelist() != dst.namelist() or dst.testzip():
            raise ValueError("Package structure or CRC")
        for entry in src.namelist():
            if entry == ACTORS:
                old, new = src.read(entry), dst.read(entry)
                if actor_names(old) != new or not all(ord(c) in glyphs for c in ''.join(NAMES.values())):
                    raise ValueError("Actor labels")
                changed=0
                for before,after in zip(actor_records(old),actor_records(new),strict=True):
                    if before == after: continue
                    changed+=1
                    length,=struct.unpack_from('>I',before,4)
                    if before[:8+length] != after[:8+length]:
                        raise ValueError("Actor identifier changed")
                if changed!=59: raise ValueError("Unexpected actor records")
            elif entry != name and src.read(entry) != dst.read(entry):
                raise ValueError(entry)
        data = dst.read(name)
        if translate(src.read(name), table, complete=True) != data or translate(data,{}) != data:
            raise ValueError("Language mismatch")
    pos = 39
    counts = [0,0,0]
    for count in (88,471,636):
        length, _ = struct.unpack_from("<II",data,pos)
        pos += 8+2*count+length
        for _ in range(count):
            n, = struct.unpack_from("<H",data,pos)
            value = data[pos+2:pos+2+n].decode()
            pos += 3+n
            missing = {c for c in value if c.isprintable() and ord(c) not in glyphs}
            if missing:
                raise ValueError((value,missing))
            counts[0 if any('\u4e00'<=c<='\u9fff' for c in value) else 1 if value.strip() else 2] += 1
    if pos != len(data) or counts[1] != list(table.values()).count('='):
        raise ValueError(counts)
    print(Path(apk).name, "Chinese / preserved / blank", counts)

if __name__ == "__main__":
    verify(*sys.argv[1:])
