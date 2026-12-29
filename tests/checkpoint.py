"""Read-only snapshot of the isolated MC1 benchmark profile. Never emits save data."""
import argparse
from binascii import crc32
from hashlib import sha256
import json
from pathlib import Path
import re
import subprocess


PACKAGE = 'local.sand.bench'
GUEST = b'com.gameloft.android.GAND.GloftMCHP'
PROFILE = f"files/rdcompat-v1/{GUEST.hex()}/{b'benchmark'.hex()}"
MAGIC = b'RDCOMPAT\x01'


def parse_slot(name, raw):
    """Mirror profile.rs v1 and fail on a damaged slot even if the guest can recover."""
    if not 21 <= len(raw) <= 1024 * 1024 or not raw.startswith(MAGIC):
        raise ValueError(f'{name}: invalid profile header or size')
    body = raw[:-4]
    if crc32(body) != int.from_bytes(raw[-4:], 'little'):
        raise ValueError(f'{name}: CRC mismatch')
    generation = int.from_bytes(body[9:17], 'little')
    if generation == 0 or name != f'slot{generation % 4}':
        raise ValueError(f'{name}: unexpected generation {generation}')
    offset = 17
    files = {}
    while offset < len(body):
        if len(body) - offset < 5 or len(files) >= 128:
            raise ValueError(f'{name}: invalid entry header')
        key_size = body[offset]
        size = int.from_bytes(body[offset+1:offset+5], 'little')
        offset += 5
        start = offset + key_size
        end = start + size
        if not key_size or end > len(body):
            raise ValueError(f'{name}: invalid entry length')
        key = body[offset:start].decode('utf-8')
        if key in files:
            raise ValueError(f'{name}: duplicate entry')
        files[key] = body[start:end]
        offset = end
    save = files.get('app/SaveGame.bin')
    return dict(generation=generation, slot=name, sha256=sha256(raw).hexdigest(),
                save_bytes=len(save) if save is not None else None,
                save_sha256=sha256(save).hexdigest() if save is not None else None)


def snapshot(adb):
    listing = adb('shell', 'run-as', PACKAGE, 'ls', '-1', PROFILE).decode().splitlines()
    if 'pending' in listing:
        raise RuntimeError('Profile commit in progress, retry later')
    slots = [parse_slot(name, adb('exec-out', 'run-as', PACKAGE, 'cat', f'{PROFILE}/{name}'))
             for name in listing if re.fullmatch(r'slot[0-3]', name)]
    slots.sort(key=lambda item: item['generation'])
    if not slots or not slots[-1]['save_bytes']:
        raise ValueError('No current benchmark SaveGame.bin')
    return slots


def compare(previous, current, expect):
    if previous['device'] != current['device'] or previous['profile'] != current['profile']:
        raise ValueError('Unrelated device or profile')
    old, new = previous['slots'][-1], current['slots'][-1]
    if expect == 'unchanged':
        if previous['slots'] != current['slots']:
            raise ValueError('Profile slots changed')
    elif new['generation'] <= old['generation'] or new['save_sha256'] == old['save_sha256']:
        raise ValueError('No newer generation with changed SaveGame.bin')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('device')
    parser.add_argument('--sdk', type=Path, default=Path(__file__).resolve().parents[2]/'mc2-android/.tools/sdk')
    parser.add_argument('--before', type=Path)
    parser.add_argument('--expect', choices=['unchanged', 'changed'])
    args = parser.parse_args()
    if not re.fullmatch(r'emulator-[0-9]+', args.device):
        parser.error('Use an emulator serial')
    if bool(args.before) != bool(args.expect):
        parser.error('Use --before and --expect together')

    def adb(*cmd):
        return subprocess.check_output([args.sdk/'platform-tools/adb.exe', '-s', args.device, *cmd],
                                       timeout=10)

    slots = snapshot(adb)
    if slots != snapshot(adb):
        raise RuntimeError('Profile changed during capture, retry later')
    result = dict(device=args.device, profile=PROFILE, slots=slots)
    if args.before:
        compare(json.loads(args.before.read_text(encoding='utf-8-sig')), result, args.expect)
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
