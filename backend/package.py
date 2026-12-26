#!/usr/bin/env python3
"""Build standalone Linux releases of Mindarchy Share, independent of Qt."""
import argparse
import gzip
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parent
SERVER = './cmd/mindarchy-server'
PLATFORMS = ('amd64', 'arm64')
# Explicit allowlist. Never ship a working database, local config, old binaries,
# test credentials or desktop sources from the checkout.
FILES = ('README.md', 'share', 'compose.yaml', 'mindarchy-share.service', 'Caddyfile.example')


def bundle_notices(folder, env):
    def go(*args):
        return subprocess.check_output(['go', *args], cwd=ROOT, env=env, text=True).strip()

    notices = folder / 'licenses'
    notices.mkdir()
    goroot = Path(go('env', 'GOROOT'))
    shutil.copyfile(goroot / 'LICENSE', notices / 'Go-LICENSE')
    template = r'{{with .Module}}{{if not .Main}}{{.Path}}@{{.Version}}{{"\t"}}{{.Dir}}{{end}}{{end}}'
    modules = go('list', '-mod=readonly', '-deps', '-f', template, SERVER)
    manifest = [go('version'), f"Target linux/{env['GOARCH']}"]
    for row in sorted(set(modules.splitlines())):
        module, directory = row.split('\t', 1)
        manifest.append(module)
        target = notices / module
        target.mkdir(parents=True)
        for file in Path(directory).iterdir():
            if file.is_file() and file.name.upper().startswith(('LICENSE', 'COPYING', 'NOTICE', 'PATENTS')):
                shutil.copyfile(file, target / file.name)
        if not any(target.iterdir()):
            raise RuntimeError(f'Missing license for {module}')
    (folder / 'BUILD.txt').write_text('\n'.join(manifest) + '\n', encoding='utf-8')


def build(arch, output):
    env = dict(os.environ, GOOS='linux', GOARCH=arch, CGO_ENABLED='0', GOWORK='off')
    name = f'mindarchy-share-linux-{arch}.tar.gz'
    with tempfile.TemporaryDirectory(dir=output) as temp:
        folder = Path(temp) / 'mindarchy-share'
        folder.mkdir()
        for filename in FILES:
            shutil.copyfile(ROOT / 'selfhost' / filename, folder / filename)
        shutil.copyfile(ROOT.parent / 'LICENSE.md', folder / 'LICENSE.md')
        subprocess.run(['go', 'build', '-mod=readonly', '-buildvcs=false', '-trimpath',
                        '-ldflags=-s -w', '-o', folder / 'mindarchy-server', SERVER],
                       cwd=ROOT, env=env, check=True)
        bundle_notices(folder, env)
        archive = Path(temp) / name
        with archive.open('wb') as raw, gzip.GzipFile(filename='', mode='wb', fileobj=raw, mtime=0) as zipped:
            with tarfile.open(fileobj=zipped, mode='w') as tar:
                for file in [folder, *sorted(folder.rglob('*'))]:
                    info = tar.gettarinfo(str(file), arcname=file.relative_to(temp).as_posix())
                    info.mtime = info.uid = info.gid = 0
                    info.uname = info.gname = ''
                    if file.is_dir():
                        info.mode = 0o755
                        tar.addfile(info)
                    else:
                        info.mode = 0o755 if file.name in ('share', 'mindarchy-server') else 0o644
                        with file.open('rb') as src:
                            tar.addfile(info, src)
        digest = hashlib.sha256(archive.read_bytes()).hexdigest()
        checksum = Path(temp) / (name + '.sha256')
        checksum.write_text(f'{digest}  {name}\n', encoding='ascii')
        for file in (archive, checksum):
            print(file.replace(output / file.name))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--arch', choices=PLATFORMS, help='Build just this CPU architecture (default both)')
    parser.add_argument('--output-dir', type=Path, default=ROOT.parent / 'dist' / 'share-server')
    args = parser.parse_args()
    output = args.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    for arch in ([args.arch] if args.arch else PLATFORMS):
        build(arch, output)


if __name__ == '__main__':
    main()
