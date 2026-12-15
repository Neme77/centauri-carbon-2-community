"""Export the twelve CRLF sources as pinned LF inputs for the qualified component builds."""
import argparse
import hashlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# SHA-256 of the LF copies used for R4.7 before restoring repository line endings.
SHA256 = {
    "cc2-control/src/connections/cli.h": "e1d47aaac5da5d6225d1ab567990034ead30238fa49cdb6e4af1804efebeea2c",
    "cc2-control/src/connections/pin.h": "824fb05ed45c5dca20635240b1f75657820f005ce973e220c38c280a3b101d6d",
    "cc2-control/src/connections_http.h": "7e84619bf5c96b5749b145172aa64fb743bda18ecca3f05e19a286a33096db6f",
    "cc2-control/src/experiments.h": "402a9d35c9a725afbcc5fe0e8de25338a228acbde00a18460f87d5b979d057ef",
    "experimental/canvas-rfid/lifecycle/app_binding_tx.h": "7daeab7dcb80366b855a53eb4ae41df8f0bbfb46e43f83ab02c2f1cbddf2cc6b",
    "experimental/canvas-rfid/lifecycle/app_binding_worker.c": "7d7140cdb0eca4c974680e0f88debb327ac9697d43460143a640fde5c1931fa4",
    "experimental/canvas-rfid/lifecycle/coordinator.c": "758325719266a9c91d201cf187dd69840c40121890e15e227f9057bac3d07f21",
    "experimental/canvas-rfid/lifecycle/normal_flow.h": "6696f5cfc6caa53a3088fab1b5c781b2dffb18bec4152e66e035d569a8072677",
    "experimental/canvas-rfid/lifecycle/stage_worker.c": "3bae4775ad24aecb39347b0dc468d79e729d98917a07716c2cf4ada1714dd3f5",
    "experimental/network-connections/boot.h": "3544f6c47071e094f68aaf42c502ab765627b79b36d63e2953573b6a1f3bbdc6",
    "experimental/network-connections/cli.h": "83280cb8cd045bde956ca9b316cb440d7cdf832993a48791c7c59e46401ff874",
    "experimental/network-connections/manager.c": "a645ff21c36735b66549949a9a3fd853ee3bf059fed6b26b068bdae0916c0f9e"
}


def source_bytes(name, root=ROOT):
    expected = SHA256[name]
    data = (root / name).read_bytes()
    lf = data.replace(b'\r\n', b'\n')
    if lf.replace(b'\n', b'\r\n') != data or hashlib.sha256(lf).hexdigest() != expected:
        raise ValueError(f'Unexpected qualified source or line endings for {name}')
    return lf


def export(directory):
    sources = {name: source_bytes(name) for name in SHA256}
    directory.mkdir(mode=0o700, exist_ok=False)
    for name, data in sources.items():
        dest = directory / name
        dest.parent.mkdir(parents=True, exist_ok=True)
        with dest.open('xb') as f:
            f.write(data)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path, help='new output directory outside the source tree')
    args = parser.parse_args()
    if args.directory.resolve().is_relative_to(ROOT):
        parser.error('Choose an output directory outside the checkout')
    export(args.directory)
