"""Build the optional 02.02.00.03 feed adapter in a new private directory."""
from pathlib import Path
import argparse
import hashlib
import json
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
REACTOR = HERE.parents[1] / "firmware-port" / "reactor"
PRINTER = "2109aa394eabd07727e45c6217936b480fd116989a86ecc9319fa1faa9074711"
CONFIG = "5a2b2c5aafb881d0628403d091f1848ae1a589144fb95c1ee142038ae1397dc0"
SOURCES = {
    "reactor_module.cpp": "5031d863903aee0758bf1b45fec73ef65a587a12a96236322a6ad10067972e7c",
    "stock2203_profile.h": "c4f423832732ff9e7ec3e2e1bf5316476f3ea6b9ff6e20a84651aec761770a8f",
    "fingerprints.h": "b41faf1edfe6fb42fad852350fb0091440545d70d9e3cd037adba811f1dc0a61",
}
# The decision is last. Use only this project's existing reactor facility.
SITES = {
    "sample": (0x5E9218, "0030a0e1013023e2"),
    "canvas": (0x5E8D20, "10482de908b08de2"),
    "reset": (0x4BE114, "10482de908b08de2"),
    "finish": (0x4A8F80, "10482de908b08de2"),
    "pause": (0x4A7348, "10482de908b08de2"),
    "used": (0x605288, "30482de90cb08de2"),
    "switch": (0x5F801C, "30482de90cb08de2"),
    "load": (0x5F57B4, "30482de90cb08de2"),
    "unload": (0x5F69B8, "30482de90cb08de2"),
    "table": (0x5FB6AC, "70482de910b08de2"),
    "open": (0x4C53D4, "8b3f4be20300a0e1"),
    "start": (0x4C5EC8, "023a4be2143043e2"),
    "residual": (0x5F9278, "0130a0e3000000ea"),
}


def digest(b):
    return hashlib.sha256(b).hexdigest()


def require(ok, label):
    if not ok:
        raise ValueError(label)


def lines_header(cfg):
    raw, = [line[3:] for line in cfg.splitlines() if line.startswith(b"S9=")]
    lines = raw.decode("ascii").split(r"\n")
    if lines[-1] == "":
        lines.pop()
    index, = [i for i, line in enumerate(lines) if line == "FDS_CLEAN_REMAINING_FILAMENT"]
    require(index == 10 and lines[index-1] == "M400", "unrecognised S9")
    offsets = [0]
    for line in lines:
        offsets.append(offsets[-1]+len(line))
    return (f"#define S9_INDEX {index}u\n#define S9_COUNT {len(lines)}u\n"
            "static const unsigned short s9_offset[] = {" +
            ",".join(map(str, offsets)) + "};\nstatic const char s9_text[] =\n" +
            "\n".join(json.dumps(line) for line in lines) + ";\n")


def once(src, old, new):
    require(src.count(old) == 1, "unexpected reactor source")
    return src.replace(old, new)


def prepare(printer, config, target):
    image = printer.read_bytes()
    cfg = config.read_bytes()
    require(digest(image) == PRINTER and digest(cfg) == CONFIG, "unsupported native pair")
    src = {}
    for name, pin in SOURCES.items():
        data = (REACTOR / name).read_bytes().replace(b"\r\n", b"\n")
        require(digest(data) == pin, "reactor source mismatch: "+name)
        src[name] = data.decode("utf8")
    # Keep the existing 2203 reactor address translation and its four checks.
    module = src["reactor_module.cpp"].replace("stock13_", "stock2203_")
    profile = src["stock2203_profile.h"]
    declarations, mapping, guards, calls = [], [], [], []
    for name, (pc, code) in SITES.items():
        data = bytes.fromhex(code)
        require(image[pc-0x10000:pc-0x10000+8] == data, name+" binding")
        require((pc % 4096) <= 4088, name+" crosses page")
        declarations.append('extern "C" void feed_entry_'+name+'();')
        mapping.append(f"    case {pc:#x}: return {pc:#x};")
        guards.append(f'  !std::memcmp(reinterpret_cast<void*>({pc:#x}),"' +
                      "".join(f"\\x{b:02x}" for b in data)+'",8)')
        calls.append(f"  patch({pc:#x},reinterpret_cast<void*>(&feed_entry_{name}));")
    anchor = "    default: std::abort();"
    profile = once(profile, anchor, "\n".join(mapping)+"\n"+anchor)
    anchor = "__attribute__((constructor)) static void activate(){"
    module = once(module, anchor, "\n".join(declarations)+"\n"+anchor)
    anchor = ' int marker=open("/opt/usr/cc2-reactor-runtime-v2/activation.marker"'
    optional = " if (\n"+" &&\n".join(guards)+") {\n"+"\n".join(calls)+"\n }\n"
    module = once(module, anchor, optional+anchor)
    target.mkdir(parents=True, exist_ok=False)
    for name, body in (("s9_lines.h", lines_header(cfg)), ("reactor_module.cpp", module),
                       ("stock2203_profile.h", profile), ("fingerprints.h", src["fingerprints.h"])):
        (target / name).write_bytes(body.encode("utf8"))


def build(work, prefix):
    flags = ["-marm", "-mcpu=cortex-a7", "-mfpu=neon-vfpv4", "-mfloat-abi=hard",
             "-fPIC", "-fvisibility=hidden", "-fno-strict-aliasing", "-Wall", "-Wextra", "-Werror"]
    def run(*cmd):
        subprocess.run(cmd, check=True, cwd=work)
    run(prefix+"-gcc", *flags, "-std=c11", "-O2", "-I.", "-c", HERE/"feed.c", "-o", "feed.o")
    run(prefix+"-gcc", *flags, "-c", HERE/"entries.S", "-o", "entries.o")
    run(prefix+"-g++", *flags, "-O0", "-std=c++14", "-fno-omit-frame-pointer", "-fexceptions",
        "-funwind-tables", "-pthread", "-DCC2_REACTOR_STOCK13", "-shared", "-Wl,--no-undefined",
        "-Wl,-z,relro,-z,now", "-Wl,-z,noexecstack", "reactor_module.cpp", "feed.o", "entries.o",
        "-o", "private528.so", "-ldl", "-lm")
    return (work/"private528.so").read_bytes()


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("printer", type=Path)
    ap.add_argument("config", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--prefix", default="/opt/cc2-cross/toolchain-out/bin/arm-cortex_a15-linux-gnueabihf")
    args = ap.parse_args()
    require(not args.output.exists(), "preserve existing output")
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)/"source"
        prepare(args.printer, args.config, work)
        artifact = build(work, args.prefix)
        with args.output.open("xb") as f:
            f.write(artifact)
        print("PRIVATE_528_ARM", len(artifact), digest(artifact))
