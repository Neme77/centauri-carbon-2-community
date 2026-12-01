"""Committed builder inputs must match the SHA-256 values pinned in firmware_builder.py.

Objective: catch a byte-level drift (for example a line-ending normalisation that
drops a trailing CR) as soon as it is committed. Without this check it only
surfaces at preflight, and only for someone who has the restricted inputs needed
to run a full build; the other builder tests skip before reaching these files.
"""
from pathlib import Path
import hashlib
import importlib.util
import re

BASE=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('builder_pins',BASE/'core/firmware_builder.py')
b=importlib.util.module_from_spec(spec);spec.loader.exec_module(b)

pinned={
    'components/ssh/sshd.init':b.EXPECTED['sshd_init'],
    'components/ssh/sshd_config':b.EXPECTED['sshd_config'],
    'patches/z-offset/patch_zoffset.py':b.EXPECTED['zoffset_patcher'],
    'dualtrust/apply_dualtrust.py':b.EXPECTED['dual_patcher'],
    'tools/cc2_sig_tool_v1.1.py':b.EXPECTED['sig_tool'],
    'patches/http-upload/http_upload_v1.json':b.HTTP_UPLOAD_MANIFEST_SHA256,
    'keys/cc2_stock_public.pem':b.PUBLIC_HASHES['stock'],
    'dualtrust/cc2_community_release_public.pem':b.PUBLIC_HASHES['community'],
    'core/reactor_component.py':b.REACTOR_HELPER_SHA256,
    'core/camera_component.py':b.CAMERA_HELPER_SHA256,
    **{'core/'+name: value for name, value in b.INTEGRATION_HELPERS.items()},
    **{'../../'+name: value for name, value in b.INTEGRATION_INPUTS.items()},
}
# The launcher pins the builder itself, and stage_stock13.py pins the .13 port
# manifests inline; neither pin is compared with the committed file anywhere else.
spec=importlib.util.spec_from_file_location('launcher_pins',BASE/'launch_helpers/run_build.py')
launcher=importlib.util.module_from_spec(spec);spec.loader.exec_module(launcher)
pinned['core/firmware_builder.py']=launcher.BUILDER_SHA256
stage13=(BASE/'core/stage_stock13.py').read_text(encoding='utf-8')
manifests13=dict(re.findall(r"'([a-z0-9]+13-manifest\.json)',\s*'([0-9a-f]{64})'",stage13))
assert sorted(manifests13)==['camera13-manifest.json','http13-manifest.json','network13-manifest.json'],manifests13
pinned.update({'../../experimental/firmware-port/'+name: value for name, value in manifests13.items()})

for relative,expected in pinned.items():
    actual=hashlib.sha256((BASE/relative).read_bytes()).hexdigest()
    assert actual==expected,f'{relative}: SHA-256 {actual} does not match pinned {expected}'

print(f'PASS: {len(pinned)} committed builder inputs match their pinned SHA-256 values.')
