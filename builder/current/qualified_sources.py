"""Export the thirteen CRLF sources as pinned LF inputs for the qualified component builds."""
import argparse
import hashlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# SHA-256 of the LF copies used in the qualified component build.
SHA256 = {
    "cc2-control/src/connections/cli.h": "e1d47aaac5da5d6225d1ab567990034ead30238fa49cdb6e4af1804efebeea2c",
    "cc2-control/src/connections/pin.h": "e47985665aff4f48e1c2ca74a375115439dd8ee21c4764f83e358eb2afeb2149",
    "cc2-control/src/connections_http.h": "7e84619bf5c96b5749b145172aa64fb743bda18ecca3f05e19a286a33096db6f",
    "cc2-control/src/experiments.h": "402a9d35c9a725afbcc5fe0e8de25338a228acbde00a18460f87d5b979d057ef",
    "experimental/canvas-rfid/lifecycle/app_binding_tx.h": "7daeab7dcb80366b855a53eb4ae41df8f0bbfb46e43f83ab02c2f1cbddf2cc6b",
    "experimental/canvas-rfid/lifecycle/app_binding_worker.c": "7d7140cdb0eca4c974680e0f88debb327ac9697d43460143a640fde5c1931fa4",
    "experimental/canvas-rfid/lifecycle/coordinator.c": "758325719266a9c91d201cf187dd69840c40121890e15e227f9057bac3d07f21",
    "experimental/canvas-rfid/lifecycle/normal_flow.h": "6696f5cfc6caa53a3088fab1b5c781b2dffb18bec4152e66e035d569a8072677",
    "experimental/canvas-rfid/lifecycle/stage_worker.c": "3bae4775ad24aecb39347b0dc468d79e729d98917a07716c2cf4ada1714dd3f5",
    "experimental/network-connections/boot.h": "15265cc58b3ffdd158e94e8bcf1700aa03237fa5b8c9d996508081bad0fe4a9b",
    "experimental/network-connections/bootstrap.h": "e878c8967fc0a89bf8ef4085114e4b7859492b0718bcad19277855a916fd15d8",
    "experimental/network-connections/cli.h": "83280cb8cd045bde956ca9b316cb440d7cdf832993a48791c7c59e46401ff874",
    "experimental/network-connections/manager.c": "a26e08e23df569232bed80cabfa99097b6eded48708a93456008d65ed33e7d83"
}


# The legacy build needs the original HTTP-only input under its original
# export name. The live panel now also supports TLS. Never substitute it for
# the reviewed file, even when the latter is missing.
def source_path(name, root=ROOT):
    if name == 'cc2-control/src/connections_http.h':
        return root / 'builder/current/components/connections/qualified/connections_http.h'
    return root / name


def source_bytes(name, root=ROOT):
    expected = SHA256[name]
    data = source_path(name, root).read_bytes()
    lf = data.replace(b'\r\n', b'\n')
    if lf.replace(b'\n', b'\r\n') != data or hashlib.sha256(lf).hexdigest() != expected:
        raise ValueError(f'Unexpected qualified source or line endings for {name}')
    return lf


def manual_canvas_flow():
    """Only for the coordinator in the classic 02.02.00.03 recipe."""
    data = source_bytes('experimental/canvas-rfid/lifecycle/normal_flow.h')
    old = b'SC_BASE "/transfer-worker"'
    if data.count(old) != 3:
        raise ValueError('Missing worker digest or exec path')
    result = data.replace(old, b'"/rom/opt/inst/cc2-rfid-base-migration/manual-worker"')
    if hashlib.sha256(result).hexdigest() != '095f7478b0fa9a038983300313def4595dc00c513fd488be92d1e325dcff1ca8':
        raise ValueError('Unexpected manual coordinator input')
    return result


def manual_canvas_stage():
    """Select the immutable active decoder only for the classic 02.02.00.03 recipe."""
    data = source_bytes('experimental/canvas-rfid/lifecycle/stage_worker.c')
    old = b'strict?SC_BASE "/libcc2-rfid.so"'
    if data.count(old) != 1:
        raise ValueError('Missing strict scanner module binding')
    result = data.replace(old, b'strict?SC_PREFIX "/rom/opt/inst/cc2-rfid-base-migration/libcc2-rfid-418.so"')
    if hashlib.sha256(result).hexdigest() != 'f443de43c6b4cf8848a37ca3d0499e7ab33f2b3e78c2a8b2943113c544dbf7f6':
        raise ValueError('Unexpected strict scanner module')
    return result


def export(directory, *, manual_canvas=False):
    sources = {name: source_bytes(name) for name in SHA256}
    if manual_canvas:
        sources['experimental/canvas-rfid/lifecycle/normal_flow.h'] = manual_canvas_flow()
        sources['experimental/canvas-rfid/lifecycle/stage_worker.c'] = manual_canvas_stage()
    directory.mkdir(mode=0o700, exist_ok=False)
    for name, data in sources.items():
        dest = directory / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        with dest.open('xb') as f:
            f.write(data)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path, help='new output directory outside the source tree')
    parser.add_argument('--manual-canvas', action='store_true',
                        help='bind the coordinator to the verified ROM worker and active module')
    args = parser.parse_args()
    if args.directory.resolve().is_relative_to(ROOT):
        parser.error('Choose an output directory outside the checkout')
    export(args.directory, manual_canvas=args.manual_canvas)
