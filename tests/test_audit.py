import io
import unittest
from zipfile import ZipFile

from audit import inspect_data, verify


class InputTests(unittest.TestCase):
    def test_changed_apk_rejected(self):
        with self.assertRaisesRegex(ValueError, "unexpected apk"):
            verify(io.BytesIO(b"broken"), "apk")

    def test_empty_archive_rejected(self):
        stream = io.BytesIO()
        with ZipFile(stream, "w"):
            pass
        with ZipFile(stream) as data, self.assertRaises(ValueError):
            inspect_data(data)

    def test_multiple_roots_rejected(self):
        stream = io.BytesIO()
        with ZipFile(stream, "w") as data:
            for root in ("one/", "two/"):
                data.writestr(root+"data_common.pak", b"")
        with ZipFile(stream) as data, self.assertRaises(ValueError):
            inspect_data(data)
