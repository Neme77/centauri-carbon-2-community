"""Offline change for two exact Classic GUI pairs. Builds a private delta, never a firmware package."""
from pathlib import Path
import tempfile,hashlib,io,struct,sys,subprocess,json
HERE=Path(__file__).resolve().parent
BASE_SHA='616ee5dcf594c5d827658086347ace6802d86743cba54b9451a1568977d9c8d2'
SITE=0x640b8
VIRTUAL=0x10000
GAP=0x21f3f4
def sha(x):return hashlib.sha256(x).hexdigest()
def require(value):
    if not value:raise ValueError("Unexpected Classic input, layout or compiled code")
def bl(where,dest):
    offset=dest-where-8
    require(not offset%4 and -(1<<25)<=offset<1<<25)
    return struct.pack('<I',0xeb000000|((offset//4)&0xffffff))
def assemble(zig):
    from elftools.elf.elffile import ELFFile
    with tempfile.TemporaryDirectory() as work:
        subprocess.run([str(zig),'clang','-target','armv7-none-eabi','-c',str(HERE/'complete.S'),'-o','complete.o'],cwd=work,check=True)
        obj=ELFFile(io.BytesIO((Path(work)/'complete.o').read_bytes()))
    require(not any(s['sh_type'] in ('SHT_REL','SHT_RELA') and s['sh_size'] for s in obj.iter_sections()))
    return obj.get_section_by_name('.text').data()
def prepare(raw,payload):
    from elftools.elf.elffile import ELFFile
    require(sha(raw) in PAIRS)
    elf=ELFFile(io.BytesIO(raw))
    blocks=[(i,x) for i,x in enumerate(elf.iter_segments()) if x['p_type']=='PT_LOAD']
    require(len(blocks)==3)
    ix,rx=blocks[0]
    require(rx['p_vaddr']==VIRTUAL and rx['p_flags']==5 and rx['p_offset']==0 and rx['p_memsz']==rx['p_filesz']==GAP-3)
    end=GAP+len(payload)
    require(0<len(payload)<=0x200 and not len(payload)%4 and not any(raw[GAP-3:end]))
    require(end<=blocks[1][1]['p_offset'] and (end-1)//4096==(GAP-1)//4096)
    require(not any(s['sh_size'] and s['sh_offset']<end and s['sh_offset']+s['sh_size']>GAP for s in elf.iter_sections()))
    require(raw[SITE-VIRTUAL:SITE-VIRTUAL+4]==bl(SITE,0xb5df4))
    hdr=elf['e_phoff']+ix*elf['e_phentsize']+16
    edits=[(hdr,struct.pack('<II',end,end)),(SITE-VIRTUAL,bl(SITE,VIRTUAL+GAP)),(GAP,payload)]
    out=bytearray(raw)
    for off,value in edits:out[off:off+len(value)]=value
    require(len(out)==len(raw))
    return bytes(out),dict(model='CC2 Classic',scope='Home completion only, PC review, no installation',source=sha(raw),result=sha(out),
        changes=[dict(file_offset=off,original=raw[off:off+len(v)].hex(),replacement=v.hex()) for off,v in edits])

LIB_SHA='86332dddd0278db36ce3b49b21efd43b387d0494a9cf09d6113dbcb8dbb35f50'
SEMI_SHA='d1aab94239a7b492392b934048f711717c230e74ec8c4ebbead9bef6c7026db0'
SEMI_LIB_SHA='9be134a92e24fda549b456ecf7811e3baa18a211f36378957c43351b3885ec57'
PAIRS={BASE_SHA:LIB_SHA,SEMI_SHA:SEMI_LIB_SHA}
def combine(screen,library,zig):
    source=sha(screen)
    require(source in PAIRS and sha(library)==PAIRS[source] and library.count(source.encode())==1)
    result,delta=prepare(screen,assemble(zig))
    lang=library.replace(source.encode(),sha(result).encode())
    require(lang.count(sha(result).encode())==1 and lang.replace(sha(result).encode(),source.encode())==library)
    return result,lang,delta
