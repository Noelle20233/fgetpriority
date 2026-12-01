#!/usr/bin/env python3
"""Package the installable KernelSU module ZIP and its SHA-256."""
import argparse
import hashlib
import re
import shutil
import stat
import sys
import tempfile
import zipfile

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MODULE = ROOT / 'module'
EM_AARCH64 = 183


def fail(message):
    print(message, file=sys.stderr)
    raise SystemExit(1)


def elf_machine(path):
    data = path.read_bytes()[:20]
    if data[:4] != b'\x7fELF' or data[4] != 2 or data[5] != 1:
        return None
    return int.from_bytes(data[18:20], 'little')


def check_arm64(path, kind):
    machine = elf_machine(path)
    if machine != EM_AARCH64:
        fail(f'{kind} is not a little-endian arm64 ELF (e_machine={machine}): {path}')
    if kind == 'ko':
        blob = path.read_bytes()
        matches = re.findall(rb'vermagic=([0-9][^\x00\n]*)', blob)
        if not matches:
            fail(f'{kind} has no vermagic: {path}')
        print(f'ko vermagic: {matches[-1].decode("ascii", "replace")}')


def add(zf, name, data, mode):
    info = zipfile.ZipInfo(name)
    info.create_system = 3
    info.external_attr = mode << 16
    info.compress_type = zipfile.ZIP_DEFLATED
    zf.writestr(info, data)


def text_bytes(data):
    return data.replace(b'\r\n', b'\n')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--kmi', default='android16-6.12')
    parser.add_argument('--ko', help='override the module ko path')
    parser.add_argument('--outdir', default=str(ROOT / 'dist'))
    parser.add_argument('--tag', default='', help='suffix for the ZIP name, e.g. _6.12.69-android16-6')
    args = parser.parse_args()

    ko = Path(args.ko) if args.ko else MODULE / 'ko' / f'{args.kmi}_arm64_fgetpriority.ko'
    ctl = MODULE / 'fgpctl'
    hma = MODULE / 'fgp-hma'
    prop = MODULE / 'module.prop'
    for path in (ko, ctl, hma, prop):
        if not path.is_file():
            fail(f'missing {path}')

    check_arm64(ko, 'ko')
    check_arm64(ctl, 'fgpctl')
    check_arm64(hma, 'fgp-hma')

    version = ''
    for line in text_bytes(prop.read_bytes()).decode('utf-8').splitlines():
        if line.startswith('version='):
            version = line.split('=', 1)[1].strip()
    if not version:
        fail('module.prop has no version=')

    outdir = Path(args.outdir)
    outdir.mkdir(parents=True, exist_ok=True)
    zip_path = outdir / f'fgetpriority_{version}{args.tag}.zip'

    with tempfile.TemporaryDirectory(dir=outdir) as staging:
        stage = Path(staging) / 'module'
        (stage / 'ko').mkdir(parents=True)
        text_files = []
        for name in ('module.prop', 'load.sh', 'post-fs-data.sh', 'service.sh',
                     'watcher.sh', 'hma-watch.sh', 'uninstall.sh', 'customize.sh', 'webui.sh'):
            src = MODULE / name
            if not src.is_file():
                fail(f'missing {src}')
            (stage / name).write_bytes(text_bytes(src.read_bytes()))
            text_files.append(name)
        (stage / 'fgpctl').write_bytes(ctl.read_bytes())
        (stage / 'fgp-hma').write_bytes(hma.read_bytes())
        (stage / 'ko' / ko.name).write_bytes(ko.read_bytes())
        (stage / 'LICENSE').write_bytes((ROOT / 'LICENSE').read_bytes())
        (stage / 'README.md').write_bytes(text_bytes((ROOT / 'README.md').read_bytes()))
        (stage / 'docs').mkdir()
        (stage / 'docs/FGP-RULES.md').write_bytes(
            text_bytes((ROOT / 'docs/FGP-RULES.md').read_bytes()))
        (stage / 'docs/TEST-RESULTS.md').write_bytes(
            text_bytes((ROOT / 'docs/TEST-RESULTS.md').read_bytes()))
        (stage / 'webroot').mkdir()
        webroot_files = []
        for name in ('index.html', 'app.js', 'style.css'):
            src = MODULE / 'webroot' / name
            if not src.is_file():
                fail(f'missing {src}')
            (stage / 'webroot' / name).write_bytes(text_bytes(src.read_bytes()))
            webroot_files.append(name)

        with zipfile.ZipFile(zip_path, 'w') as zf:
            add(zf, 'ko/', b'', (stat.S_IFDIR | 0o755))
            add(zf, 'docs/', b'', (stat.S_IFDIR | 0o755))
            add(zf, 'webroot/', b'', (stat.S_IFDIR | 0o755))
            for name in text_files:
                mode = 0o755 if name.endswith('.sh') else 0o644
                add(zf, name, (stage / name).read_bytes(), (stat.S_IFREG | mode))
            add(zf, 'fgpctl', (stage / 'fgpctl').read_bytes(),
                (stat.S_IFREG | 0o755))
            add(zf, 'fgp-hma', (stage / 'fgp-hma').read_bytes(),
                (stat.S_IFREG | 0o755))
            add(zf, 'ko/' + ko.name, (stage / 'ko' / ko.name).read_bytes(),
                (stat.S_IFREG | 0o644))
            add(zf, 'LICENSE', (stage / 'LICENSE').read_bytes(),
                (stat.S_IFREG | 0o644))
            add(zf, 'README.md', (stage / 'README.md').read_bytes(),
                (stat.S_IFREG | 0o644))
            add(zf, 'docs/FGP-RULES.md',
                (stage / 'docs/FGP-RULES.md').read_bytes(),
                (stat.S_IFREG | 0o644))
            add(zf, 'docs/TEST-RESULTS.md',
                (stage / 'docs/TEST-RESULTS.md').read_bytes(),
                (stat.S_IFREG | 0o644))
            for name in webroot_files:
                add(zf, 'webroot/' + name,
                    (stage / 'webroot' / name).read_bytes(),
                    (stat.S_IFREG | 0o644))

    digest = hashlib.sha256(zip_path.read_bytes()).hexdigest()
    sha_path = zip_path.with_suffix(zip_path.suffix + '.sha256')
    sha_path.write_text(f'{digest} *{zip_path.name}\n', encoding='ascii')
    print(zip_path)
    print(f'sha256={digest}')
    print(sha_path)
    return 0


if __name__ == '__main__':
    sys.exit(main())