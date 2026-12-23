"""Independent PNG parser: verify checksums, dimensions and lossless export."""
from pathlib import Path
import hashlib
import json
import struct
import zlib



def decode(data):
    assert data[:8]==b'\x89PNG\r\n\x1a\n'
    p=8;compressed=[];header=None
    while p<len(data):
        length=struct.unpack_from('>I',data,p)[0];kind=data[p+4:p+8];body=data[p+8:p+8+length]
        assert len(body)==length
        assert zlib.crc32(kind+body)&0xffffffff==struct.unpack_from('>I',data,p+8+length)[0]
        if kind==b'IHDR':header=struct.unpack('>IIBBBBB',body)
        elif kind==b'IDAT':compressed.append(body)
        elif kind==b'IEND':assert p+12==len(data)
        p+=length+12
    assert p==len(data) and header is not None
    width,height,bits,color,compression,filter_method,interlace=header
    assert bits==8 and color in (2,6) and (compression,filter_method,interlace)==(0,0,0)
    bpp=3 if color==2 else 4;stride=width*bpp
    raw=zlib.decompress(b''.join(compressed));assert len(raw)==height*(stride+1)
    previous=bytearray(stride);rgba=bytearray()
    for y in range(height):
        start=y*(stride+1);mode=raw[start];assert mode<=4
        row=bytearray(raw[start+1:start+1+stride])
        for x in range(stride):
            a=row[x-bpp] if x>=bpp else 0;b=previous[x];c=previous[x-bpp] if x>=bpp else 0
            predict=0
            if mode==1:predict=a
            elif mode==2:predict=b
            elif mode==3:predict=(a+b)//2
            elif mode==4:
                q=a+b-c;pa,pb,pc=abs(q-a),abs(q-b),abs(q-c)
                predict=a if pa<=pb and pa<=pc else b if pb<=pc else c
            row[x]=(row[x]+predict)&255
        if bpp==4:rgba+=row
        else:
            for x in range(0,stride,3):rgba+=row[x:x+3]+b'\xff'
        previous=row
    return width,height,bytes(rgba)


def encode(width, height, rgba):
    if width < 1 or height < 1 or len(rgba) != width*height*4:
        raise ValueError("Invalid RGBA dimensions")
    def chunk(kind, body):
        return (struct.pack('>I', len(body))+kind+body+
                struct.pack('>I', zlib.crc32(kind+body)&0xffffffff))
    rows=b''.join(b'\0'+rgba[y*width*4:(y+1)*width*4] for y in range(height))
    return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,6,0,0,0))+
            chunk(b'IDAT',zlib.compress(rows,9))+chunk(b'IEND',b''))


def recolor_background(width, height, rgba, entry):
    """Change only the connected flat background, including its rounded edge.

    Do not recolour matching greys inside a disconnected illustration or button.
    Low-alpha edge RGB may differ by premultiplication rounding; the tolerance
    is at most half a byte in premultiplied space, and zero for opaque pixels.
    """
    source = bytes(entry['source_rgb'])
    target = bytes(entry['target_rgb'])
    x, y = entry['seed']
    if len(source) != 3 or len(target) != 3 or not (0 <= x < width and 0 <= y < height):
        raise ValueError('Invalid native background recipe')
    seed = y * width + x
    if rgba[seed*4:seed*4+4] != source + b'\xff':
        raise ValueError('Native background seed changed')
    pixels = bytearray(rgba)
    seen = bytearray(width * height)
    pending = [seed]
    changed = 0
    while pending:
        pos = pending.pop()
        if seen[pos]:
            continue
        seen[pos] = 1
        i = pos * 4
        alpha = rgba[i+3]
        if not alpha or any(abs(rgba[i+c] - source[c]) * alpha > 127 for c in range(3)):
            continue
        pixels[i:i+3] = target
        changed += 1
        x, y = pos % width, pos // width
        if x: pending.append(pos-1)
        if x+1 < width: pending.append(pos+1)
        if y: pending.append(pos-width)
        if y+1 < height: pending.append(pos+width)
    if changed != entry['background_pixels']:
        raise ValueError('Native background extent changed')
    return pixels


# The .13 control page draws its cells, keypad, panels and buttons from a second
# resource set (ctl_*_WxH) in four neutral greys. Each grey becomes the theme
# colour of the same role; antialiased greys between them follow the same line,
# and from light grey up (icons, text) every pixel stays as it is. Green
# accents become the theme cyan with their own brightness. Every other pixel
# (orange heat glyphs, illustrations, alpha) is unchanged.
GREY_RAMP = (
    (0, (6, 8, 12)),
    (31, (14, 18, 26)),     # page and panels (stock 30,30,32)
    (47, (23, 30, 41)),     # cards (stock 47,48,47)
    (56, (28, 37, 50)),     # tracks and tips (stock 56,56,55)
    (60, (32, 44, 60)),     # keys and active cells (stock 60,62,59)
    (80, (42, 53, 69)),     # raised buttons (stock 80,80,80)
    (140, (140, 140, 140)),
)


def grey_ramp_pixel(r, g, b):
    if max(r, g, b) - min(r, g, b) <= 8:
        level = (r + g + b) / 3
        if level >= GREY_RAMP[-1][0]:
            return r, g, b
        for (l0, c0), (l1, c1) in zip(GREY_RAMP, GREY_RAMP[1:]):
            if level <= l1:
                t = (level - l0) / (l1 - l0)
                return tuple(int(round(a + (b2 - a) * t)) for a, b2 in zip(c0, c1))
    if g > r * 1.3 and g > b * 1.3:
        k = min(1.0, g / 175)
        return tuple(min(255, int(round(c * k))) for c in (126, 234, 216))
    return r, g, b


def grey_ramp(rgba):
    pixels = bytearray(rgba)
    for i in range(0, len(pixels), 4):
        if pixels[i+3]:
            pixels[i:i+3] = bytes(grey_ramp_pixel(*pixels[i:i+3]))
    return pixels


def recolor(data, entry):
    # Check exact owner-supplied bytes before decoding any resource.
    if hashlib.sha256(data).hexdigest()!=entry['baseline_sha256']:
        raise ValueError('Unsupported native glyph: '+entry['name'])
    width,height,rgba=decode(data)
    if (width,height)!=(entry['width'],entry['height']):
        raise ValueError('Native glyph dimensions changed')
    operation = entry.get('operation', 'green_glyph')
    if operation == 'background':
        pixels = recolor_background(width, height, rgba, entry)
    elif operation == 'grey_ramp':
        pixels = grey_ramp(rgba)
    elif operation == 'green_glyph':
        pixels=bytearray(rgba)
        for i in range(0,len(pixels),4):
            r,g,b,a=pixels[i:i+4]
            if a and g>r*1.3 and g>b*1.3:
                pixels[i:i+3]=bytes((126,234,216))
    else:
        raise ValueError('Unknown native recolor operation')
    if hashlib.sha256(pixels).hexdigest()!=entry['expected_rgba_sha256']:
        raise ValueError('Unexpected recolor result')
    output=encode(width,height,pixels)
    if decode(output)!=(width,height,bytes(pixels)):
        raise ValueError('PNG round-trip mismatch')
    return output
