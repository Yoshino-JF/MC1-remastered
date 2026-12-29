from pathlib import Path
from io import BytesIO
import sys, struct, shutil, zipfile, os, re
from collections import Counter
HERE = Path(__file__).resolve().parent
ACTORS = 'data/structs/metatypes.gmap'
NAMES = {'Jones':'琼斯','Vendette':'文德特','Fox':'福克斯','Ryan':'瑞安',
         'Dozer':'推土机','Jackson':'杰克逊','Bonnard':'博纳尔','Coupal':'库帕尔',
         'Drouin':'德鲁安','Francoeur':'弗朗克尔','Khris':'克里斯','Leblond':'勒布隆',
         'Maurice':'莫里斯','Nazair':'纳泽尔','Baz':'巴兹','Franky':'弗兰基',
         'Ben':'本','Pvt. NoName':'无名列兵'}

def actor_records(blob):
    count,=struct.unpack_from('>I',blob)
    pos=4
    for _ in range(count):
        n,=struct.unpack_from('>I',blob,pos)
        pos+=4
        if n>len(blob)-pos: raise ValueError('short actor record')
        yield blob[pos:pos+n]
        pos+=n
    if pos!=len(blob): raise ValueError('actor archive size')

def actor_names(blob, *, scene=False):
    # Only the length-prefixed display field. Never rename mission/animation IDs.
    records=list(actor_records(blob))
    hits=0
    for name,zh in NAMES.items():
        src=name.encode()
        dst=zh.encode()
        field=struct.pack('>I',len(src))+src
        pattern=rb'(?<=\x00\x00\x00\x64\x00\x00\x00[\x30\x38\x3a\x3c])'+re.escape(field)+rb'(?=\x00\x00\x13\x88)'
        n=0
        for i,record in enumerate(records):
            if field not in record: continue
            records[i],matches=re.subn(pattern,lambda _:struct.pack('>I',len(dst))+dst,record)
            n+=matches
        if not n and not scene: raise ValueError('actor not found: '+name)
        hits+=n
    if not scene and hits!=59: raise ValueError('actor count: '+str(hits))
    return blob[:4]+b''.join(struct.pack('>I',len(r))+r for r in records)

def overlay(raw,changes):
    # The game reads local records in order. Keep untouched compressed data
    # byte-for-byte and emit (source offset, length) or (-1, length, literal).
    parts=[]
    with zipfile.ZipFile(BytesIO(raw)) as z:
        entries=z.infolist()
        offsets=[e.header_offset for e in entries]+[z.start_dir]
        if offsets!=sorted(offsets) or offsets[0]!=0: raise ValueError("archive order")
        out=BytesIO()
        with zipfile.ZipFile(out,'w') as dest:
            for i,entry in enumerate(entries):
                key=entry.filename
                start=out.tell()
                if key not in changes:
                    entry.header_offset=start
                    out.write(raw[offsets[i]:offsets[i+1]])
                    dest.start_dir=out.tell()
                    dest.filelist.append(entry)
                    dest.NameToInfo[key]=entry
                    parts.append((offsets[i],start,out.tell()))
                else:
                    dest.writestr(key,changes[key],entry.compress_type)
                    parts.append((-1,start,out.tell()))
            directory=out.tell()
        result=out.getvalue()
        parts.append((-1,directory,len(result)))
    with zipfile.ZipFile(BytesIO(result)) as archive:
        if archive.testzip() or any(archive.read(k)!=v for k,v in changes.items()):
            raise ValueError("invalid localized archive")
    patch=bytearray(struct.pack('>II',len(raw),len(result)))
    for offset,start,end in parts:
        patch+=struct.pack('>iI',offset,end-start)
        if offset==-1: patch+=result[start:end]
    return bytes(patch)

def scene_overlay(raw):
    changes={}
    with zipfile.ZipFile(BytesIO(raw)) as z:
        for entry in z.filelist:
            if not entry.filename.endswith('.gmap'): continue
            src=z.read(entry)
            if not any(name.encode() in src for name in NAMES): continue
            dst=actor_names(src,scene=True)
            if src!=dst: changes[entry.filename]=dst
    return overlay(raw,changes)

sys.path.insert(0,str(HERE.parent/'out/fonttools'))
def read_table(path):
    table={}
    for line in path.read_text(encoding='utf8').splitlines():
        # Several original keys contain significant spaces, including trailing ones.
        key,value=line.split('\t')
        if not value.strip() or key in table: raise ValueError('invalid entry: '+key)
        table[key]=value.replace('\\n','\n')
    return table

def formats(value):
    # %v is the game's version marker. A percent after a number is literal.
    return re.findall(rb'%[siv%]|\d+%|%|\n',value)

def translate(data, table, *, complete=False):
    p=39
    output=bytearray(data[:p])
    used=set()
    occurrences=Counter()
    for count in (88,471,636):
        a,b=struct.unpack_from('<II',data,p)
        p+=8
        names=data[p:p+2*count+a]
        keys=names[2*count:].split(b'\0')[:-1]
        p+=len(names)
        end=p+2*count+b
        if len(keys)!=count: raise ValueError('invalid keys')
        values=bytearray()
        for key in keys:
            n,=struct.unpack_from('<H',data,p)
            value=data[p+2:p+2+n]
            p+=3+n
            if data[p-1]!=0: raise ValueError('invalid record')
            key=key.decode()
            occurrences[key]+=1
            if occurrences[key]>1: key+='#'+str(occurrences[key])
            if value.strip():
                if key not in table:
                    if complete: raise ValueError('missing entry: '+key)
                else:
                    used.add(key)
                    if table[key]!='=':
                        replacement=table[key].encode()
                        if formats(value)!=formats(replacement) or b'\0' in replacement:
                            raise ValueError('format string: '+key)
                        value=replacement
            values+=struct.pack('<H',len(value))+value+b'\0'
        if p!=end: raise ValueError('invalid group')
        output+=struct.pack('<II',a,len(values)-2*count)+names+values
    if p!=len(data) or used!=set(table): raise ValueError(set(table)-used)
    return bytes(output)

def prepare(src,dest):
    from fontTools import subset
    from fontTools.ttLib import TTFont
    from fontTools.varLib.instancer import instantiateVariableFont
    table=read_table(HERE/'zh.tsv')
    with zipfile.ZipFile(src) as archive:
        raw=archive.read('sandstorm/sandstorm/data_common.pak')
        scenes=archive.read('sandstorm/sandstorm/data_scenes.pak')
    (dest/'zh-scenes.bin').write_bytes(scene_overlay(scenes))
    with zipfile.ZipFile(BytesIO(raw)) as z:
        name='text.EN.lang'
        original=z.read(name)
        translated=translate(original,table,complete=True)
        if translate(original,{})!=original: raise ValueError('round trip')
        labels=actor_names(z.read(ACTORS))
    (dest/'zh.bin').write_bytes(overlay(raw,{name:translated,ACTORS:labels}))
    font=TTFont(os.environ.get('SAND_NOTO_SC','C:/Windows/Fonts/NotoSansSC-VF.ttf'))
    chars=set(map(ord,''.join(table.values())+''.join(NAMES.values())))-{10}
    if chars-set(font.getBestCmap()): raise ValueError('missing glyphs')
    sub=subset.Subsetter()
    sub.populate(unicodes=chars|set(range(32,256))|{0x2019,0x201c,0x201d,0x2026})
    sub.subset(font)
    instantiateVariableFont(font,{'wght':700},inplace=True)
    # Keep untranslated Latin labels close to the game's condensed metrics.
    from fontTools.pens.ttGlyphPen import TTGlyphPen
    from fontTools.pens.transformPen import TransformPen
    glyphs=font.getGlyphSet()
    for key in {g for cp,g in font.getBestCmap().items() if 32<=cp<=126}:
        pen=TTGlyphPen(None)
        glyphs[key].draw(TransformPen(pen,(0.71,0,0,1,0,0)))
        font['glyf'][key]=pen.glyph()
        width,lsb=font['hmtx'][key]
        font['hmtx'][key]=(round(width*.71),round(lsb*.71))
    font.save(dest/'zh.ttf')
    shutil.copyfile(HERE/'OFL.txt',dest/'OFL.txt')
    print('Localized',len(table),'keys,',len(chars),'characters')
if __name__=='__main__':
    prepare(Path(sys.argv[1]),Path(sys.argv[2]))
