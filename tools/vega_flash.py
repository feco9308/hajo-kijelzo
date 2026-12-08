#!/usr/bin/env python3
"""Vega protocol v1, real PCAN/SocketCAN only. No ST-Link or Option Bytes writes."""
from __future__ import annotations

import argparse
import hashlib
import hmac
import json
import logging
from pathlib import Path
import secrets
import struct
import sys
import time
import zlib

APP_BASE, APP_MAX = 0x08008000, 92 * 1024
CONFIG_MAGIC, META_MAGIC, INFO_MAGIC = 0x31474656, 0x314D4656, 0x31494656
DISCOVERY, STATUS, VERSION, CHALLENGE, ENTER, START, DATA, VERIFY, FINISH, REBOOT = range(1, 11)
ACK, NACK = 112, 113
ERRORS = {1: 'bad packet', 2: 'authentication failed', 3: 'wrong state',
          4: 'address/size outside application', 5: 'flash failed',
          6: 'integrity failed', 7: 'sequence mismatch', 8: 'timeout', 9: 'not provisioned'}


class FlashError(Exception):
    def __init__(self, message, code=5):
        super().__init__(message)
        self.code = code


def crc(data):
    return zlib.crc32(data) & 0xFFFFFFFF


def request_mac(key, display, command, nonce, payload=b''):
    return hmac.digest(key, b'VEGA1' + bytes([display, command]) + nonce + payload, 'sha256')


def load_key(path, display):
    obj = json.loads(Path(path).read_text(encoding='utf-8'))
    if obj['display'] != display:
        raise FlashError('Key file display ID differs from --display', 2)
    key = bytes.fromhex(obj['key'])
    if len(key) != 32 or key in (bytes(32), b'\xff' * 32):
        raise FlashError('Invalid 256-bit device key', 2)
    return key


def make_manifest(image, key):
    if not 520 <= len(image) <= APP_MAX:
        raise FlashError('Firmware size must be 520..94208 bytes', 2)
    sp, pc = struct.unpack_from('<II', image)
    magic, version = struct.unpack_from('<II', image, 512)
    if (sp & 7 or not 0x20000008 <= sp <= 0x20005700 or not pc & 1
            or not APP_BASE <= (pc & ~1) < APP_BASE + len(image) or magic != INFO_MAGIC):
        raise FlashError('Not a relocated Vega application: check build-can/sharp_lcd.bin', 2)
    header = struct.pack('<IIII', APP_BASE, len(image), crc(image), version)
    return header + hmac.digest(key, b'VEGAIMG1' + header + image, 'sha256')


def provision(args):
    if not 1 <= args.display <= 63:
        raise FlashError('Display must be 1..63', 2)
    dest = Path(args.provision)
    dest.mkdir(parents=True, exist_ok=True)
    paths = [dest / name for name in ('device.json', 'config.bin', 'metadata.bin')]
    if any(p.exists() for p in paths):
        raise FlashError('Provision directory already contains identity files; will not overwrite', 2)
    image = args.firmware.read_bytes()
    key = secrets.token_bytes(32)
    manifest = make_manifest(image, key)
    prefix = struct.pack('<II', CONFIG_MAGIC, args.display) + key
    config = prefix + struct.pack('<II', crc(prefix), 0)
    prefix = struct.pack('<II', META_MAGIC, 0) + manifest
    metadata = prefix + struct.pack('<II', crc(prefix), 0)
    paths[0].write_text(json.dumps({'display': args.display, 'key': key.hex()}, indent=2) + '\n', encoding='utf-8')
    paths[1].write_bytes(config)
    paths[2].write_bytes(metadata)
    print(f'Identity and initial metadata generated in {dest}. No hardware write performed.')
    print('Keep device.json private and backed up; the key cannot be recovered through CAN.')


def prepare_metadata(args):
    key = load_key(args.key, args.display)
    if args.config:
        prefix = struct.pack('<II', CONFIG_MAGIC, args.display) + key
        expected = prefix + struct.pack('<II', crc(prefix), 0)
        if args.config.read_bytes() != expected:
            raise FlashError('Config binary differs from device ID/key or has invalid CRC', 2)
    manifest = make_manifest(args.firmware.read_bytes(), key)
    prefix = struct.pack('<II', META_MAGIC, 0) + manifest
    Path(args.prepare_metadata).write_bytes(prefix + struct.pack('<II', crc(prefix), 0))
    print('Application metadata prepared offline.')


class Link:
    def __init__(self, bus, display, timeout, retries):
        self.bus, self.display, self.timeout, self.retries = bus, display, timeout, retries

    def send(self, command, seq=0, payload=bytes(4), display=None):
        import can
        packet = struct.pack('<BBH', 1, command, seq) + payload
        if len(packet) != 8:
            raise FlashError('Internal packet length error', 2)
        self.bus.send(can.Message(arbitration_id=0x600 + (self.display if display is None else display),
                                  is_extended_id=False, data=packet), timeout=self.timeout)

    def receive(self, deadline):
        while time.monotonic() < deadline:
            msg = self.bus.recv(max(0, deadline - time.monotonic()))
            if msg is None:
                break
            if (msg.is_extended_id or msg.is_error_frame or msg.is_remote_frame or msg.is_fd
                    or len(msg.data) != 8 or msg.data[0] != 1):
                continue
            if not 0x681 <= msg.arbitration_id <= 0x6BF:
                continue
            command, seq = struct.unpack_from('<BH', msg.data, 1)
            return msg.arbitration_id - 0x680, command, seq, bytes(msg.data[4:])
        raise FlashError('CAN response timed out', 4)

    def drain(self):
        # A bounded drain also works on a loaded instrument bus.
        for _ in range(256):
            if self.bus.recv(0) is None:
                break

    def exchange(self, command, payload=b'', length=4, *, seq=0, attempts=None):
        count = self.retries + 1 if attempts is None else attempts
        for attempt in range(count):
            self.drain()
            if command == DATA:
                self.send(command, seq, payload)
            elif payload:
                for pos in range(0, len(payload), 4):
                    self.send(command, pos // 4, payload[pos:pos + 4])
                    # The application polls RX FIFO in main, also serving USB.
                    time.sleep(0.005)
            else:
                self.send(command)
            answer = {}
            deadline = time.monotonic() + self.timeout
            try:
                while True:
                    node, op, frag, data = self.receive(deadline)
                    if node != self.display:
                        continue
                    # A fragmented control request may be rejected at any
                    # fragment, not only fragment zero. Surface that NACK.
                    if op == NACK and (command != DATA or frag == seq):
                        error = int.from_bytes(data, 'little')
                        raise FlashError(f'NACK {error}: {ERRORS.get(error, "unknown")}', 6)
                    if command in (DISCOVERY, STATUS, VERSION, CHALLENGE, 0x20):
                        if op == command and frag < length // 4:
                            answer[frag] = data
                            if len(answer) == length // 4:
                                return b''.join(answer[i] for i in range(length // 4))
                    elif op == ACK and frag == (seq if command == DATA else 0):
                        return data
            except FlashError as exc:
                if exc.code != 4 or attempt + 1 == count:
                    raise
                logging.warning('Timeout, retry %d/%d command=%d seq=%d', attempt + 1, count - 1, command, seq)
        raise FlashError('No response', 4)

    def authenticate(self, command, key, payload=b''):
        # Fresh challenge on retry; never replay a consumed nonce.
        for attempt in range(self.retries + 1):
            try:
                nonce = self.exchange(CHALLENGE, length=16)
                tag = request_mac(key, self.display, command, nonce, payload)
                return self.exchange(command, payload + tag, attempts=1)
            except FlashError as exc:
                if exc.code != 4 or attempt == self.retries:
                    raise
                time.sleep(0.2)

    def status(self):
        data = self.exchange(STATUS, length=16)
        mode, provisioned, valid, failed = data[:4]
        size, version, error = struct.unpack_from('<III', data, 4)
        return {'display': self.display, 'mode': {1: 'bootloader', 2: 'application'}.get(mode, 'unknown'),
                'provisioned': provisioned, 'app_valid': valid, 'failed_boots': failed,
                'image_size': size, 'version': f'0x{version:08x}', 'last_error': error}

    def wait_mode(self, mode, timeout=8):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            try:
                status = self.status()
                if status['mode'] == mode:
                    return status
            except FlashError as exc:
                if exc.code != 4:
                    raise
            time.sleep(0.1)
        raise FlashError(f'Device did not enter {mode}', 4)


def scan(link):
    link.drain()
    link.send(DISCOVERY, display=0)
    responses = {}
    deadline = time.monotonic() + link.timeout
    while True:
        try:
            node, op, seq, data = link.receive(deadline)
        except FlashError as exc:
            if exc.code == 4:
                break
            raise
        if op == DISCOVERY and seq < 4:
            responses.setdefault(node, {})[seq] = data
    devices = [node for node, frames in responses.items() if len(frames) == 4]
    for node in sorted(devices):
        link.display = node
        print(json.dumps(link.status()))
    if not devices:
        raise FlashError('No Vega CAN devices responded', 4)


def update(link, args):
    key = load_key(args.key, args.display)
    image = args.firmware.read_bytes()
    manifest = make_manifest(image, key)
    expected_version = int.from_bytes(manifest[12:16], 'little')
    print('Before:', json.dumps(link.status()))
    old_version = int.from_bytes(link.exchange(VERSION), 'little')
    print(f'Current version: 0x{old_version:08x}; new: 0x{expected_version:08x}')
    link.authenticate(ENTER, key)
    link.wait_mode('bootloader')
    # Application ENTER reset invalidated the volatile authenticated session.
    link.authenticate(ENTER, key)
    link.authenticate(START, key, manifest)
    padded = image + b'\xff' * (-len(image) % 4)
    for offset in range(0, len(padded), 4):
        seq = offset // 4
        ack = link.exchange(DATA, padded[offset:offset + 4], seq=seq)
        if int.from_bytes(ack, 'little') != seq + 1:
            raise FlashError('Wrong DATA acknowledgement', 6)
        if offset % 4096 == 0:
            print(f'Write {offset}/{len(image)} bytes', flush=True)
    print('Verifying image...', flush=True)
    link.exchange(VERIFY)
    print('Committing image...', flush=True)
    link.exchange(FINISH)
    print('Rebooting device...', flush=True)
    link.authenticate(REBOOT, key)
    status = link.wait_mode('application', 15)
    new_version = int.from_bytes(link.exchange(VERSION), 'little')
    if new_version != expected_version:
        raise FlashError(f'Post-update version mismatch: 0x{new_version:08x}', 7)
    # Wait for the application's boot-health acknowledgement, then recheck.
    print('Waiting for application health...', flush=True)
    time.sleep(5.2)
    status = link.status()
    if status['mode'] != 'application' or status['failed_boots']:
        raise FlashError('Application did not remain healthy after update', 7)
    print('CAN UPDATE VERIFIED:', json.dumps(status))


def parser():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--backend', choices=['pcan', 'socketcan'], default='pcan')
    p.add_argument('--channel', default=None)
    p.add_argument('--bitrate', type=int, default=250000)
    p.add_argument('--display', type=int, default=1)
    p.add_argument('--firmware', type=Path)
    p.add_argument('--key', type=Path)
    p.add_argument('--config', type=Path, help='Validate config.bin when preparing offline metadata')
    p.add_argument('--timeout', type=float, default=3)
    p.add_argument('--retries', type=int, default=3)
    group = p.add_mutually_exclusive_group()
    group.add_argument('--scan', action='store_true')
    group.add_argument('--status', action='store_true')
    group.add_argument('--version', action='store_true')
    group.add_argument('--diagnose', action='store_true', help='List real PCAN adapters without bus writes')
    group.add_argument('--provision', metavar='DIRECTORY', help='Generate identity and initial metadata OFFLINE')
    group.add_argument('--prepare-metadata', metavar='FILE', help='Offline metadata using an existing device key')
    group.add_argument('--probe', action='store_true', help='Real echo test with vega_can_probe, display 1')
    return p


def main(argv=None):
    args = parser().parse_args(argv)
    logging.basicConfig(level=logging.INFO, format='%(levelname)s %(message)s')
    try:
        if not 1 <= args.display <= 63 or not 0.05 <= args.timeout <= 60 or not 0 <= args.retries <= 10:
            raise FlashError('Invalid display, timeout or retry count', 2)
        if args.bitrate != 250000:
            raise FlashError('This firmware is built for 250000 bit/s; change both ends together', 2)
        if args.provision:
            if not args.firmware:
                raise FlashError('--provision requires --firmware', 2)
            provision(args)
            return 0
        if args.prepare_metadata:
            if not args.firmware or not args.key:
                raise FlashError('--prepare-metadata requires --firmware and --key', 2)
            prepare_metadata(args)
            return 0
        try:
            import can
        except ImportError as exc:
            raise FlashError('Install tools/requirements.txt with this Python interpreter', 3) from exc
        if args.diagnose:
            devices = can.detect_available_configs(interfaces=['pcan'])
            print(json.dumps(devices, default=str, indent=2))
            return 0 if devices else 3
        if not any((args.scan, args.status, args.version, args.probe)) and not (args.firmware and args.key):
            raise FlashError('Update requires --firmware and --key (or use --scan/--status/--version)', 2)
        # Validate image and credentials BEFORE opening the physical adapter.
        if args.firmware and not any((args.scan, args.status, args.version, args.probe)):
            make_manifest(args.firmware.read_bytes(), load_key(args.key, args.display))
        channel = args.channel or ('PCAN_USBBUS1' if args.backend == 'pcan' else 'can0')
        kwargs = {'interface': args.backend, 'channel': channel, 'ignore_config': True}
        if args.backend == 'pcan':
            kwargs['bitrate'] = args.bitrate
        # SocketCAN bitrate is set by ip link outside this process.
        kwargs['can_filters'] = [{'can_id': 0x680, 'can_mask': 0x7C0, 'extended': False}]
        with can.Bus(**kwargs) as bus:
            link = Link(bus, args.display, args.timeout, args.retries)
            if args.probe:
                if args.display != 1:
                    raise FlashError('Probe target uses display 1', 2)
                for _ in range(10):
                    token = secrets.token_bytes(4)
                    if link.exchange(0x20, token) != token:
                        raise FlashError('Physical CAN echo mismatch', 6)
                print('REAL CAN ECHO PASS: 10/10 PCAN/STM32 round trips')
            elif args.scan:
                scan(link)
            elif args.status:
                print(json.dumps(link.status()))
            elif args.version:
                print(f'0x{int.from_bytes(link.exchange(VERSION), "little"):08x}')
            else:
                update(link, args)
        return 0
    except FlashError as exc:
        logging.error('%s', exc)
        return exc.code
    except (OSError, ValueError, KeyError) as exc:
        logging.error('%s', exc)
        return 2
    except KeyboardInterrupt:
        logging.error('Interrupted. If erasure started, device remains in CAN recovery. Rerun the full update.')
        return 130
    except Exception as exc:
        logging.error('CAN backend error: %s', exc)
        return 3


if __name__ == '__main__':
    sys.exit(main())
