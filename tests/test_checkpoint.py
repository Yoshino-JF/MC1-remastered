import unittest
from binascii import crc32
from hashlib import sha256

from checkpoint import compare, parse_slot, snapshot


def slot(seq, data=b'fixture', key=b'app/SaveGame.bin'):
    body = (b'RDCOMPAT\x01' + seq.to_bytes(8, 'little') + bytes([len(key)])
            + len(data).to_bytes(4, 'little') + key + data)
    return body + crc32(body).to_bytes(4, 'little')


class CheckpointTests(unittest.TestCase):
    def test_wraparound(self):
        def adb(*args):
            self.assertEqual(args[1:3], ('run-as', 'local.sand.bench'))
            if args[3] == 'ls':
                return b'slot0\nslot1\nslot2\nslot3\nwriter.lock\n'
            self.assertEqual(args[3], 'cat')
            return slot(int(args[-1][-1]) or 4)
        slots = snapshot(adb)
        self.assertEqual([s['generation'] for s in slots], [1, 2, 3, 4])
        self.assertEqual(slots[-1]['save_sha256'], sha256(b'fixture').hexdigest())

    def test_reject_damage_or_wrong_slot(self):
        for raw in (slot(1)[:-1], slot(2), slot(1, key=b'')):
            with self.assertRaises(ValueError):
                parse_slot('slot1', raw)

    def test_reject_pending_and_missing_save(self):
        with self.assertRaises(RuntimeError):
            snapshot(lambda *args: b'pending\nslot1\n')
        with self.assertRaises(ValueError):
            snapshot(lambda *args: b'slot1\n' if args[3] == 'ls' else slot(1, key=b'other'))

    def test_change_requires_new_generation_and_new_payload(self):
        def sample(seq, data):
            row = parse_slot(f'slot{seq % 4}', slot(seq, data))
            return dict(device='a', profile='bench', slots=[row])
        first = sample(3, b'first')
        second = sample(4, b'second')
        compare(first, first, 'unchanged')
        compare(first, second, 'changed')
        with self.assertRaises(ValueError):
            compare(first, second, 'unchanged')
        for invalid in (first, sample(4, b'first'), sample(2, b'other'), dict(second, device='b')):
            with self.assertRaises(ValueError):
                compare(first, invalid, 'changed')
