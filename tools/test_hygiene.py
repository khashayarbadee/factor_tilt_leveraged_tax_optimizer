"""Small, temporary-file regression checks for the hygiene policy."""

import hashlib
import importlib.util
import tempfile
import unittest
from pathlib import Path

MODULE_PATH = Path(__file__).with_name("check_hygiene.py")
spec = importlib.util.spec_from_file_location("check_hygiene", MODULE_PATH)
hygiene = importlib.util.module_from_spec(spec)
spec.loader.exec_module(hygiene)


class HygieneTests(unittest.TestCase):
    def test_flags_private_content(self):
        cases = [
            "a@" + "b.org",
            "pass" + "word = " + chr(34) + "x" + chr(34),
            "C:" + chr(92) + "Users" + chr(92) + "x",
            "forbiddentoken",
        ]
        digest = hashlib.sha256(cases[-1].encode()).hexdigest()
        hygiene.FORBIDDEN_SHA256.add(digest)
        try:
            with tempfile.TemporaryDirectory() as directory:
                path = Path(directory) / "test.txt"
                for value in cases:
                    path.write_text(value, encoding="utf-8")
                    self.assertTrue(hygiene.inspect(path))
                path.write_text("safe text", encoding="utf-8")
                self.assertFalse(hygiene.inspect(path))
        finally:
            hygiene.FORBIDDEN_SHA256.remove(digest)


if __name__ == "__main__":
    unittest.main()
