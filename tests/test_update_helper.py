import importlib.util
import io
from pathlib import Path
import tarfile
import tempfile
import unittest

spec = importlib.util.spec_from_file_location('updater', Path(__file__).parents[1] / 'scripts/update-linux.py')
updater = importlib.util.module_from_spec(spec)
spec.loader.exec_module(updater)

class UpdateArchiveTests(unittest.TestCase):
    def test_only_regular_relative_files_are_extracted(self):
        for name, kind, rejected in [('plugin/data/file', tarfile.REGTYPE, False),
                                     ('../escape', tarfile.REGTYPE, True),
                                     ('/absolute', tarfile.REGTYPE, True),
                                     ('plugin/link', tarfile.SYMTYPE, True),
                                     ('plugin/hardlink', tarfile.LNKTYPE, True)]:
            with self.subTest(name=name, kind=kind), tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                package = root / 'package'
                with tarfile.open(package, 'w:gz') as archive:
                    entry = tarfile.TarInfo(name)
                    entry.type = kind
                    entry.size = 0
                    entry.linkname = '/tmp/escape' if kind != tarfile.REGTYPE else ''
                    archive.addfile(entry, io.BytesIO())
                if rejected:
                    with self.assertRaises(ValueError):
                        updater.extract_package(package, root / 'extracted')
                else:
                    updater.extract_package(package, root / 'extracted')
                    self.assertTrue((root / 'extracted/plugin/data/file').is_file())

if __name__ == '__main__':
    unittest.main()
