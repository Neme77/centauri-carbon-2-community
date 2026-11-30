# SPDX-License-Identifier: GPL-3.0-or-later
"""Add the long-press pop-ups to an owner-supplied CC2 Community screen program.

Never loads or executes the vendor program. Only the exact supported input is
accepted, and the file size does not change:

- the payload's code and constants go into the zero-filled tail of the
  program's executable page range (after the native read-only data and before
  the first writable page), and the executable segment's sizes grow to cover it;
- the payload's zero-initialised state goes directly after the native BSS, and
  the writable segment's memory size (and the .bss section size) grow to cover it;
- the Home view's show entry in the program's view table is pointed at the
  payload's entry, which calls the original function first.

Everything else in the file stays byte-identical; apply() checks that.
"""
import hashlib
import struct

# CC2 Community V4.4.4 screen program: ELEGOO 02.01.01.13, the multilingual
# display with the large G-code preview fix (experimental/native-display).
V444 = {
    'input_sha256': '607dce1bae40f19a82f2318a71f769cf2394e2fc45d84090dcd308a0bc686c9e',
    'home_show': 0x0005c1dc,    # ui_view_home_home_show
    'view_entry': 0x00190cf4,   # its pointer in the view table (.rodata)
}
PT_LOAD = 1
PF_X, PF_W, PF_R = 1, 2, 4
PAGE = 0x1000
TEXT_ALIGN, BSS_ALIGN = 8, 16
BSS_MAX = 0x4000
SHT_NOBITS = 8


def program_headers(elf):
    phoff, = struct.unpack_from('<I', elf, 0x1c)
    phentsize, phnum = struct.unpack_from('<HH', elf, 0x2a)
    return [(phoff + i * phentsize, struct.unpack_from('<8I', elf, phoff + i * phentsize)) for i in range(phnum)]


def section_headers(elf):
    shoff, = struct.unpack_from('<I', elf, 0x20)
    shentsize, shnum = struct.unpack_from('<HH', elf, 0x2e)
    return [(shoff + i * shentsize, struct.unpack_from('<10I', elf, shoff + i * shentsize)) for i in range(shnum)]


def file_offset(elf, va):
    for _, (kind, off, vaddr, _, filesz, _, _, _) in program_headers(elf):
        if kind == PT_LOAD and vaddr <= va and va + 4 <= vaddr + filesz:
            return off + va - vaddr
    raise ValueError(f'address {va:#x} is not file-backed')


def _segments(elf):
    if elf[:4] != b'\x7fELF' or elf[4] != 1 or elf[5] != 1:
        raise ValueError('not a 32-bit little-endian ELF')
    loads = [(at, h) for at, h in program_headers(elf) if h[0] == PT_LOAD]
    rx = [(at, h) for at, h in loads if h[6] == PF_R | PF_X]
    rw = [(at, h) for at, h in loads if h[6] == PF_R | PF_W and h[5] > h[4]]
    if len(rx) != 1 or len(rw) != 1:
        raise ValueError('expected one executable segment and one writable segment with BSS')
    return loads, rx[0], rw[0]


def layout(program):
    """Where a payload may go in this program: {text, text_limit, bss, bss_limit}."""
    loads, (_, rx), (_, rw) = _segments(program)
    _, rx_off, rx_va, _, rx_filesz, rx_memsz, _, _ = rx
    _, rw_off, rw_va, _, rw_filesz, rw_memsz, _, _ = rw
    if rx_off != 0 or rx_filesz != rx_memsz:
        raise ValueError('unexpected executable segment')
    text = (rx_va + rx_filesz + TEXT_ALIGN - 1) & ~(TEXT_ALIGN - 1)
    # The tail must stay below the first writable page and inside bytes the file
    # already has before the writable segment's data.
    text_limit = min(rw_va & ~(PAGE - 1), rx_va + rw_off)
    shoff, = struct.unpack_from('<I', program, 0x20)
    text_limit = min(text_limit, rx_va + shoff) if shoff > rx_filesz else text_limit
    for _, h in loads:
        if h[1] > rx_filesz:
            text_limit = min(text_limit, rx_va + h[1])
    if text_limit <= text:
        raise ValueError('no room after the executable segment')
    if any(program[rx_off + rx_filesz:text_limit - rx_va]):
        raise ValueError('the space after the executable segment is not zero-filled')
    bss = (rw_va + rw_memsz + BSS_ALIGN - 1) & ~(BSS_ALIGN - 1)
    bss_limit = bss + BSS_MAX
    for _, h in loads:
        if h[2] >= rw_va + rw_memsz:
            bss_limit = min(bss_limit, h[2] & ~(PAGE - 1))
    if bss_limit <= bss:
        raise ValueError('no room after the native BSS')
    return {'text': text, 'text_limit': text_limit, 'bss': bss, 'bss_limit': bss_limit}


def payload_segments(elf):
    """(text_va, text_bytes, bss_va, bss_size, entry) of a linked payload.

    The payload has one R+X segment with file contents and at most one R+W
    segment without file contents (zero-initialised state only).
    """
    if elf[:4] != b'\x7fELF' or elf[4] != 1 or elf[5] != 1:
        raise ValueError('payload is not a 32-bit little-endian ELF')
    entry, = struct.unpack_from('<I', elf, 0x18)
    loads = [h for _, h in program_headers(elf) if h[0] == PT_LOAD and h[5]]
    text = [h for h in loads if h[6] == PF_R | PF_X]
    data = [h for h in loads if h[6] != PF_R | PF_X]
    if len(text) != 1 or len(data) > 1:
        raise ValueError('payload must have one code segment and at most one state segment')
    _, off, tva, _, filesz, memsz, _, _ = text[0]
    if filesz != memsz:
        raise ValueError('payload code segment has uninitialised space')
    bva, bsize = 0, 0
    if data:
        _, _, bva, _, dfilesz, bsize, flags, _ = data[0]
        if dfilesz or flags != PF_R | PF_W:
            raise ValueError('payload state must be zero-initialised (no .data)')
    if not tva <= entry < tva + filesz:
        raise ValueError('payload entry is outside its code')
    return tva, bytes(elf[off:off + filesz]), bva, bsize, entry


def apply(program, payload, profile=V444):
    """The patched program, or ValueError. Neither input is modified."""
    if hashlib.sha256(program).hexdigest() != profile['input_sha256']:
        raise ValueError('unsupported screen program (sha256 differs)')
    where = layout(program)
    tva, code, bva, bsize, entry = payload_segments(payload)
    if tva != where['text'] or tva + len(code) > where['text_limit']:
        raise ValueError(f'payload code must be linked at {where["text"]:#x} and end by {where["text_limit"]:#x}')
    if bsize and (bva != where['bss'] or bva + bsize > where['bss_limit']):
        raise ValueError(f'payload state must be linked at {where["bss"]:#x} and end by {where["bss_limit"]:#x}')
    view = file_offset(program, profile['view_entry'])
    if struct.unpack_from('<I', program, view)[0] != profile['home_show']:
        raise ValueError('the view table entry is not the Home show function')

    elf = bytearray(program)
    _, (rx_at, rx), (rw_at, rw) = _segments(program)
    start = rx[1] + tva - rx[2]
    elf[start:start + len(code)] = code
    size = tva + len(code) - rx[2]
    struct.pack_into('<II', elf, rx_at + 16, size, size)
    if bsize:
        old_end = rw[2] + rw[5]
        struct.pack_into('<I', elf, rw_at + 20, bva + bsize - rw[2])
        bss = [(at, s) for at, s in section_headers(program) if s[1] == SHT_NOBITS and s[3] + s[5] == old_end]
        if len(bss) != 1:
            raise ValueError('cannot identify the .bss section')
        at, s = bss[0]
        struct.pack_into('<I', elf, at + 20, bva + bsize - s[3])
    struct.pack_into('<I', elf, view, entry)

    # Only the payload bytes, the two segment headers, the .bss size and the view entry may differ.
    allowed = set(range(start, start + len(code))) | set(range(rx_at + 16, rx_at + 24)) | set(range(view, view + 4))
    if bsize:
        allowed |= set(range(rw_at + 20, rw_at + 24)) | set(range(bss[0][0] + 20, bss[0][0] + 24))
    changed = {i for i, (a, b) in enumerate(zip(program, elf)) if a != b}
    if len(elf) != len(program) or not changed <= allowed:
        raise ValueError('patch changed bytes outside the payload, headers and view entry')
    return bytes(elf)


def linker_script(where):
    """Linker script placing the payload where layout() found room."""
    return f'''/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Generated by build.py from patch.layout() for the supplied screen program. */
ENTRY(nui_home_show)
MEMORY {{
  code  (rx) : ORIGIN = {where["text"]:#x}, LENGTH = {where["text_limit"] - where["text"]:#x}
  state (rw) : ORIGIN = {where["bss"]:#x}, LENGTH = {where["bss_limit"] - where["bss"]:#x}
}}
PHDRS {{ code PT_LOAD FLAGS(5); state PT_LOAD FLAGS(6); }}
SECTIONS {{
  .text : {{ *(.text.nui_home_show) *(.text*) }} > code :code
  .rodata : {{ *(.rodata*) }} > code :code
  .data : {{ *(.data*) }} > state :state
  .bss (NOLOAD) : {{ *(.bss*) *(COMMON) }} > state :state
  /DISCARD/ : {{ *(.comment) *(.ARM.attributes) *(.note*) *(.ARM.exidx*) }}
}}
ASSERT(SIZEOF(.data) == 0, "payload state must be zero-initialised (no .data)")
'''


if __name__ == '__main__':
    import sys
    if len(sys.argv) != 4:
        raise SystemExit('usage: patch.py SCREEN_PROGRAM PAYLOAD_ELF OUTPUT')
    out = apply(open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read())
    with open(sys.argv[3], 'wb') as f:
        f.write(out)
    print('output sha256', hashlib.sha256(out).hexdigest())
