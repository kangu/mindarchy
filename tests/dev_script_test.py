import importlib.util
from pathlib import Path
import unittest


DEV_SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "dev.py"
SPEC = importlib.util.spec_from_file_location("mindarchy_dev", DEV_SCRIPT)
dev = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(dev)


class DevScriptTest(unittest.TestCase):
    def test_testing_cache_accepts_cmake_uninitialized_type(self):
        self.assertTrue(dev.testing_enabled("BUILD_TESTING:UNINITIALIZED=ON\n"))

    def test_testing_cache_rejects_disabled_value(self):
        self.assertFalse(dev.testing_enabled("BUILD_TESTING:BOOL=OFF\n"))

    def test_testing_cache_requires_entry(self):
        self.assertFalse(dev.testing_enabled("CMAKE_GENERATOR:INTERNAL=Unix Makefiles\n"))


if __name__ == "__main__":
    unittest.main()
