# SPDX-License-Identifier: GPL-3.0-or-later
"""Build a matched screen and language library from private Community 4.5 inputs.
Requires Zig 0.15.2 and pyelftools. This command never runs the GUI or installs it.
Keep both output files private. The 4.4.4 build and installer stay separate.
"""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import subprocess
import shutil
from elftools.elf.elffile import ELFFile
import patch

HERE = Path(__file__).resolve().parent
PROFILES = {
    'community': (
        '1733f4b0579856957fe5294805bfe069bb59ceac8a971d2c095db54c404dcb9d',
        '3039887c3d04fe1c1fcbfc024063797588af439537ba89460fb548639dc35f0f',
        [(332, 79), (332, 139)], 0xea07360e),
    'semi': (
        'e163012121e78d03d93bf2b2114c7ccd83ed0cdd58b96c8821ee645d744de1c3',
        'addb416848dc83b752d0df4165bc41f5e864f04ab89688111d6a085441f3490a',
        [(88, 122), (154, 122)], 0xe92d4010),
}
SHOW, VIEW = 0x5c264, 0x194b00
HOME, BTNS = 0x25edf0, 0x25eeb8

def need(ok, msg):
    if not ok:
        raise ValueError(msg)

def digest(data):
    return hashlib.sha256(data).hexdigest()

def qualify(gui, lib, style):
    g, l, pos, insn = PROFILES[style]
    need(digest(gui) == g and digest(lib) == l, 'unsupported or mixed GUI and display library')
    need(lib.count(g.encode()) == 1, 'language library must bind exactly one GUI')
    image = ELFFile(io.BytesIO(gui))
    need(image['e_machine'] == 'EM_ARM' and image['e_type'] == 'ET_EXEC', 'expected ARM executable')
    syms = image.get_section_by_name('.symtab')
    for name, addr, size in (('ui_view_home_home_show', SHOW, 36), ('home_menu', HOME, 4),
                             ('btn', BTNS, 32), ('setting_set_menu', 0x25faa8, 4),
                             ('tileview_set_tile', 0x25fb34, 4), ('ui_view_set_set_show', 0x739f4, 44),
                             ('font_info', 0x1331444, 132)):
        need(sum(s['st_value'] == addr and s['st_size'] == size for s in syms.get_symbol_by_name(name)) == 1, name)
    def unpack(fmt, va):
        return struct.unpack_from(fmt, gui, patch.file_offset(gui, va))
    need(unpack('<5I', VIEW - 12) == (0x5deec, 0x5e3dc, 0x5c8d4, SHOW, 0x5c178), 'wrong Home row')
    need(unpack('<I', SHOW)[0] == insn, 'original Home entry changed')
    need(unpack('<5I', 0x197ed8) == (0x74d30, 0x74ef0, 0x73a20, 0x739f4, 0x74f2c), 'Settings view')
    need(unpack('<II', 0x5decc) == (BTNS-4, 0x255fd4), 'button table mismatch')
    need([unpack('<hh', 0x255e98 + i*40) for i in (3, 4)] == pos, 'unexpected card layout')
    need(unpack('<hh', 0x255e98 + 7*40) == ((332,199) if style=='community' else (273,220)), 'chamber card')
    return {'input_sha256': g, 'home_show': SHOW, 'view_entry': VIEW}

def symbols(gui, needed):
    image = ELFFile(io.BytesIO(gui))
    table = image.get_section_by_name('.symtab')
    names = {}
    for symbol in table.iter_symbols():
        key = symbol.name
        if key in needed and symbol['st_info']['type'] == 'STT_FUNC' and symbol['st_shndx'] != 'SHN_UNDEF':
            need(key not in names and symbol['st_value'] and not symbol['st_value'] % 4, key)
            names[key] = symbol['st_value']
    plt = image.get_section_by_name('.plt')
    rel = image.get_section_by_name('.rel.plt')
    dyn = image.get_section_by_name('.dynsym')
    need(plt['sh_size'] == 20 + 12 * rel.num_relocations(), 'unknown ARM PLT')
    for i, reloc in enumerate(rel.iter_relocations()):
        key = dyn.get_symbol(reloc['r_info_sym']).name
        if key not in needed:
            continue
        va = plt['sh_addr'] + 20 + 12*i
        a, b, c = struct.unpack_from('<III', plt.data(), 20+12*i)
        need((a >> 12, b >> 12, c >> 12) == (0xe28fc, 0xe28cc, 0xe5bcf), 'unexpected import stub')
        def imm(ins):
            return ((ins & 255) * 0x100000001 >> (2*((ins >> 8) & 15))) & 0xffffffff
        need(va+8+imm(a)+imm(b)+(c & 4095) == reloc['r_offset'] and key not in names, key)
        names[key] = va
    need(set(names) == needed, 'missing symbols ' + str(sorted(needed-set(names))))
    return names

def compile_arm(zig, out, where, gui):
    def run(*cmd):
        subprocess.run([str(zig), *cmd], cwd=out, check=True, timeout=180)
    compiler = Path(shutil.which(str(zig)) or zig).resolve()
    run('clang', '-target', 'armv7-none-eabihf', '-isystem', str(compiler.parent/'lib/include'), '-mcpu=cortex-a7', '-marm', '-mfpu=vfpv3-d16',
        '-std=c11', '-O2', '-DNUI_45', '-Wall', '-Wextra', '-Werror', '-ffreestanding', '-fno-pic',
        '-fno-stack-protector', '-fno-unwind-tables', '-fno-builtin', '-ffunction-sections',
        '-fdata-sections', '-mno-unaligned-access', '-g0', '-c', str(HERE/'nui.c'), '-o', 'nui.o')
    obj = ELFFile(io.BytesIO((out/'nui.o').read_bytes()))
    needed = {s.name for s in obj.get_section_by_name('.symtab').iter_symbols()
              if s.name and s['st_shndx'] == 'SHN_UNDEF'}
    names = symbols(gui, needed)
    script = patch.linker_script(where) + ''.join(f'{k} = 0x{v:x};\n' for k,v in sorted(names.items()))
    (out/'nui.ld').write_bytes(script.encode())
    run('ld.lld', '-static', '-m', 'armelf_linux_eabi', '-T', 'nui.ld', '--no-undefined',
        '--fatal-warnings', '--build-id=none', '-o', 'nui.elf', 'nui.o')
    payload = (out/'nui.elf').read_bytes()
    obj = ELFFile(io.BytesIO(payload))
    need(not any(s.name and s['st_shndx']=='SHN_UNDEF' for s in obj.get_section_by_name('.symtab').iter_symbols()), 'undefined symbol')
    return payload, names

def build(gui, lib, style, out, zig, reuse=None):
    profile = qualify(gui, lib, style)
    where = patch.layout(gui)
    out.mkdir(parents=True, exist_ok=True)
    if reuse is None:
        payload, names = compile_arm(zig, out, where, gui)
    else:
        payload, names = reuse
        need(names == symbols(gui, set(names)), 'symbol drift')
        (out/'nui.elf').write_bytes(payload)
    screen = patch.apply(gui, payload, profile)
    # Redirect only the verified Settings show pointer, preserving its original code.
    point = patch.file_offset(gui, 0x197ee4)
    hook, = ELFFile(io.BytesIO(payload)).get_section_by_name('.symtab').get_symbol_by_name('nui_settings_show')
    address = hook['st_value']
    start, body, *_ = patch.payload_segments(payload)
    need(start <= address < start + len(body) and not address % 4, 'invalid Settings entry')
    need(screen[point:point+4] == struct.pack('<I',0x739f4), 'Settings changed')
    screen = screen[:point] + struct.pack('<I', address) + screen[point+4:]
    language = lib.replace(digest(gui).encode(), digest(screen).encode())
    need(language.replace(digest(screen).encode(), digest(gui).encode()) == lib, 'language binding')
    need(screen[SHOW-65536:SHOW-65536+36] == gui[SHOW-65536:SHOW-65536+36], 'Home show changed')
    from completion import combine
    screen, language, _ = combine(screen, language, zig)
    expected = {
        'community': ('b1358357b9a6a5f4a076145ee660fb20bf5d63f8fbfdd9ec6cc12ed4e07e3afc',
                      'e0ca5e08a19a111045cb4c190ac86c03e0d75658945411c9df07b2f8293a2223'),
        'semi': ('e5e10a54d112bf7ecd68a00dc587c5742e15b5cb801929cb509835ba464882ec',
                 '22092f3cd1f3b84e1aa668d991be058ae79b757bbeba33032706a9fed47bc8db'),
    }
    need((digest(screen), digest(language)) == expected[style], 'unqualified completion build')
    # The 4.5 port relocated a literal suffix of ifreq.ifr_name as a pointer.
    # Require the known full pair above and the complete two-word ARM store.
    start = 0x219820
    before = bytes.fromhex('630306e3320c46e310008de5e10d0ce3300040e314008de5')
    after = bytes.fromhex('630306e3320c46e310008de5610e06e3300040e314008de5')
    need(screen[start:start + len(before)] == before, 'unexpected Home interface')
    previous = digest(screen).encode()
    screen = screen[:start] + after + screen[start + len(before):]
    need(language.count(previous) == 1, 'unexpected language binding')
    language = language.replace(previous, digest(screen).encode())
    corrected = {'community': ('b91276f82abbf82aaf30c2f30d4606b3a4a2ebdc3255111f17f37f5ca3608a2e', 'fa023eef3a5bc27954ab25b6df6be69739d5e775f0c145fac4d52534e4bed32c'), 'semi': ('5553e22b6c4d748303c22c7ee9b995c954b30de74926ba249ad13580013fda53', '90719f604d0eb0ff63d30622285d9ea275d150f87df2f9217eed2b164440ed5b')}
    need((digest(screen), digest(language)) == corrected[style], 'unqualified LAN pair')
    (out/'ec-eeb001-gui').write_bytes(screen)
    (out/'libcc2-native-display.so').write_bytes(language)
    t,code,b,sz,entry = patch.payload_segments(payload)
    report = dict(style=style, original_gui=digest(gui), original_language=digest(lib),
                  gui=digest(screen), library=digest(language), code_bytes=len(code), bss_bytes=sz,
                  entry=entry, settings_entry=address, symbols=names, view=VIEW, show=SHOW, payload=digest(payload),
                  text=t, bss=b, default_enabled=False, physical_trial_pending=True)
    (out/'pair.json').write_bytes((json.dumps(report,indent=2,sort_keys=True)+'\n').encode())
    return payload, names

if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--style', choices=PROFILES, required=True)
    ap.add_argument('--gui', type=Path, required=True)
    ap.add_argument('--library', type=Path, required=True)
    ap.add_argument('--out', type=Path, required=True)
    ap.add_argument('--zig', default='zig')
    a = ap.parse_args()
    need(not a.out.exists(), 'choose a new output directory')
    build(a.gui.read_bytes(), a.library.read_bytes(), a.style, a.out, a.zig)
