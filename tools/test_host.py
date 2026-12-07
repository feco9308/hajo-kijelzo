"""Pure file/protocol checks. No simulated CAN bus or STM32."""
import hashlib
import hmac
from pathlib import Path
import struct
import unittest
import subprocess
import sys
import tempfile
import vega_flash as v

class ImageChecks(unittest.TestCase):
    def setUp(self):
        self.image = bytearray(Path('build-can/sharp_lcd.bin').read_bytes())
        self.key = bytes(range(32))

    def test_build_layout(self):
        m = v.make_manifest(self.image, self.key)
        self.assertEqual(len(m), 48)
        self.assertEqual(struct.unpack_from('<I', m)[0], v.APP_BASE)
        self.assertEqual(m[16:], hmac.digest(self.key, b'VEGAIMG1' + m[:16] + self.image, 'sha256'))

    def test_bad_vectors_and_legacy_image(self):
        with self.assertRaises(v.FlashError):
            v.make_manifest(Path('build-st/sharp_lcd.bin').read_bytes(), self.key)
        for offset, word in ((0, 0x20005800), (0, 0x20005701), (4, 0x08000001), (512, 0)):
            image = self.image.copy()
            struct.pack_into('<I', image, offset, word)
            with self.assertRaises(v.FlashError):
                v.make_manifest(image, self.key)

    def test_bounds(self):
        for image in (b'', bytes(519), bytes(v.APP_MAX + 1)):
            with self.assertRaises(v.FlashError):
                v.make_manifest(image, self.key)

    def test_auth_domain(self):
        nonce = bytes(range(16))
        tag = v.request_mac(self.key, 2, v.START, nonce, b'manifest')
        self.assertEqual(tag, hmac.new(self.key, b'VEGA1\x02\x06' + nonce + b'manifest', hashlib.sha256).digest())
        self.assertNotEqual(tag, v.request_mac(self.key, 1, v.START, nonce, b'manifest'))
        self.assertNotEqual(tag, v.request_mac(self.key, 2, v.ENTER, nonce, b'manifest'))
        self.assertNotEqual(tag, v.request_mac(self.key, 2, v.START, nonce[::-1], b'manifest'))

    def test_provisioning_refuses_identity_overwrite(self):
        with tempfile.TemporaryDirectory() as folder:
            cmd = [sys.executable, 'tools/vega_flash.py', '--display', '2',
                   '--firmware', 'build-can/sharp_lcd.bin', '--provision', folder]
            first = subprocess.run(cmd, capture_output=True)
            self.assertEqual(first.returncode, 0, first.stderr)
            original = (Path(folder) / 'device.json').read_bytes()
            second = subprocess.run(cmd, capture_output=True)
            self.assertEqual(second.returncode, 2)
            self.assertEqual(original, (Path(folder) / 'device.json').read_bytes())
            config = (Path(folder) / 'config.bin').read_bytes()
            self.assertEqual(len(config), 48)
            self.assertEqual(v.crc(config[:40]), struct.unpack_from('<I', config, 40)[0])
            meta = (Path(folder) / 'metadata.bin').read_bytes()
            self.assertEqual(len(meta), 64)
            self.assertEqual(v.crc(meta[:56]), struct.unpack_from('<I', meta, 56)[0])

if __name__ == '__main__':
    unittest.main()
