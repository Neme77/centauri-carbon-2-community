"""New profile selector and source-anchor coverage; no retained matrix repeats."""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest

BUILDER=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(BUILDER/'core'))
import reactor_component
import startup_stock13

def sha(data):return hashlib.sha256(data).hexdigest()

class FinalNativeHashPolicyTests(unittest.TestCase):
    def test_policy_is_explicit_and_preserves_module_and_lifecycle_tail(self):
        self.assertFalse(startup_stock13.DEFAULT_PROFILE.deduplicate_native_hashes)
        with tempfile.TemporaryDirectory() as temporary:
            base=Path(temporary);component=base/'extensions';component.mkdir()
            modules={}
            for name in startup_stock13.PRINTER13_EXTENSIONS:
                data=('fixture '+name).encode();(component/name).write_bytes(data);modules[name]=sha(data)
            printer=reactor_component.VENDOR_SHA256
            (component/'receipt.json').write_text(json.dumps(dict(printer_sha256=printer,modules=modules)))
            reactor=base/'reactor';reactor.mkdir()
            raw=(BUILDER/'components/reactor/firmware-launcher.sh').read_bytes()
            manifest=dict(launcher_sha256=sha(raw),files={'libcc2-reactor-v2.so':'b'*64})
            data=json.dumps(manifest).encode();(reactor/'prepared-manifest.json').write_bytes(data)
            profile=startup_stock13.StartupProfile(receipt_name='receipt.json',reactor_manifest_sha256=sha(data))
            entries=[];hooks=[]
            for enabled in (False,True):
                root=base/str(enabled);(root/'etc/init.d').mkdir(parents=True);(root/'opt/inst').mkdir(parents=True)
                (root/'etc/init.d/cc2-reactor-launch').write_bytes(raw)
                startup_stock13.stage_printer_extensions(root,component,reactor,printer,
                    profile=profile._replace(deduplicate_native_hashes=enabled))
                entries.append((root/'opt/inst/cc2-printer-extensions13/launch.sh').read_bytes())
                hooks.append((root/'etc/init.d/cc2-reactor-launch').read_bytes())
            tail=b'reactor=$base/libcc2-reactor-v2.so\n'
            self.assertEqual(entries[0].split(tail,1)[1],entries[1].split(tail,1)[1])
            self.assertNotIn(b'PREPARE=retained_runtime',hooks[0])
            self.assertIn(b'PREPARE=retained_runtime',hooks[1])
            self.assertNotIn(b'native_fallback()',entries[0])
            self.assertIn(b'native_fallback()',entries[1])
            self.assertIn(b'matches "$native" '+printer.encode()+b' || native_fallback "$@"',entries[1])

    def test_changed_source_shape_cannot_silently_select_the_policy(self):
        with self.assertRaises(RuntimeError):
            reactor_component.final_native_hash_entry('#!/bin/sh\nexec unknown\n')

if __name__=='__main__':unittest.main()
