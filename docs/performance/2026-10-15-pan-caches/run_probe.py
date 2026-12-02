#!/usr/bin/env python3
"""Build the CPU-only probe against an existing macOS CMake Makefiles build."""
import argparse
from pathlib import Path
import shlex
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('document', help='Path to a map, or fixture:10000')
parser.add_argument('--build-dir', type=Path, default=ROOT / 'build-macos')
args = parser.parse_args()
build = args.build_dir.resolve()
flags = {}
for line in (build / 'CMakeFiles/canvas_test.dir/flags.make').read_text().splitlines():
    if ' = ' in line:
        key, value = line.split(' = ', 1)
        flags[key] = shlex.split(value)
link = shlex.split((build / 'CMakeFiles/canvas_test.dir/link.txt').read_text())
with tempfile.TemporaryDirectory(prefix='mindarchy-pan-probe-') as directory:
    obj = str(Path(directory) / 'probe.o')
    binary = str(Path(directory) / 'probe')
    cache = (build / 'CMakeCache.txt').read_text().splitlines()
    qt = next(line.split('=', 1)[1] for line in cache if line.startswith('Qt6Core_DIR:'))
    moc_binary = Path(qt).parents[2] / 'libexec/moc'
    subprocess.run([str(moc_binary),
                    str(HERE / 'probe.cpp'), '-o', str(Path(directory) / 'probe.moc')], check=True)
    subprocess.run([link[0], '-I' + directory, *flags['CXX_DEFINES'], *flags['CXX_INCLUDES'],
                    *flags['CXX_FLAGS'], '-c', str(HERE / 'probe.cpp'), '-o', obj],
                   cwd=build, check=True)
    link = [arg for arg in link if not arg.endswith('.cpp.o')]
    link[link.index('-o') + 1] = binary
    link.insert(link.index('-o'), obj)
    subprocess.run(link, cwd=build, check=True)
    subprocess.run([binary, args.document], check=True)
