#!/usr/bin/env python3
"""Send known NMEA PGN test vectors on an isolated REAL CAN bench only."""
import argparse
import math
import struct
import time
import can

def identifier(pgn, source):
    return (2 << 26) | (pgn << 8) | source

def vectors(invalid=False):
    angle = lambda deg: round(math.radians(deg) * 10000)
    speed = lambda knots: round(knots * 1852 / 3600 * 100)
    aws = struct.pack('<BHHB2s', 1, speed(14.2), angle(45), 0xFA, b'\xff\xff')
    tws = struct.pack('<BHHB2s', 1, speed(10.1), angle(40), 0xFB, b'\xff\xff')
    cog = struct.pack('<BBHH2s', 1, 0xFC, angle(247), speed(5.6), b'\xff\xff')
    xte = struct.pack('<BBi2s', 1, 0x30, -9260, b'\xff\xff')
    nav = bytearray(b'\xff' * 34)
    nav[0] = 1
    struct.pack_into('<I', nav, 1, 444480)  # 2.4 NM
    struct.pack_into('<I', nav, 20, 1234567)
    if invalid:
        aws = b'\x01' + b'\xff' * 4 + b'\xfa\xff\xff'
        tws = b'\x01' + b'\xff' * 4 + b'\xfb\xff\xff'
        cog = b'\x01\xfc' + b'\xff' * 6
        xte = b'\x01\x30\xff\xff\xff\x7f\xff\xff'
        nav[1:5] = b'\xff' * 4
        nav[20:24] = b'\xff' * 4
    return [(130306, aws), (130306, tws), (129026, cog), (129283, xte)], bytes(nav)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--bench', action='store_true', required=True, help='Confirm isolated test bus, never a live vessel network')
    p.add_argument('--backend', choices=['pcan', 'socketcan'], default='pcan')
    p.add_argument('--channel', default='PCAN_USBBUS1')
    p.add_argument('--source', type=int, default=42)
    p.add_argument('--seconds', type=float, default=30)
    p.add_argument('--invalid', action='store_true')
    args = p.parse_args()
    if not 0 <= args.source <= 253 or not 0 < args.seconds <= 3600:
        p.error('Invalid source or duration')
    kwargs = dict(interface=args.backend, channel=args.channel, ignore_config=True)
    if args.backend == 'pcan':
        kwargs['bitrate'] = 250000
    singles, nav = vectors(args.invalid)
    with can.Bus(**kwargs) as bus:
        until = time.monotonic() + args.seconds
        cycle = 0
        while time.monotonic() < until:
            start = time.monotonic()
            for pgn, data in singles:
                bus.send(can.Message(arbitration_id=identifier(pgn, args.source), is_extended_id=True, data=data), timeout=1)
                time.sleep(0.01)
            # 34-byte navigation fast packet: six bytes first, then 4x7.
            for frame in range(5):
                head = ((cycle % 8) << 5) | frame
                data = bytes([head, 34]) + nav[:6] if frame == 0 else bytes([head]) + nav[6 + 7*(frame-1):6 + 7*frame]
                bus.send(can.Message(arbitration_id=identifier(129284, args.source), is_extended_id=True, data=data), timeout=1)
                time.sleep(0.01)
            cycle += 1
            print(f'NMEA BENCH cycle={cycle} source={args.source} invalid={args.invalid}', flush=True)
            time.sleep(max(0, 0.5 - (time.monotonic() - start)))
    print('Sender stopped; display values should expire after five seconds.', flush=True)

if __name__ == '__main__':
    main()
