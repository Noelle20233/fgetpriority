#!/usr/bin/env python3
"""Build the static arm64 fgpctl helper with the Android NDK."""
import argparse
import hashlib
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
INCLUDE = ROOT / 'include'


def candidates():
    env = os.environ.get('ANDROID_NDK_HOME') or os.environ.get('ANDROID_NDK_ROOT')
    if env:
        yield Path(env)
    local = os.environ.get('LOCALAPPDATA')
    if local:
        yield from sorted((Path(local) / 'Android' / 'Sdk' / 'ndk').glob('*'), reverse=True)
    home = Path.home()
    yield from sorted((home / 'Android' / 'Sdk' / 'ndk').glob('*'), reverse=True)
    for base in (ROOT.parent / 'ndk', ROOT.parent / 'Android' / 'Sdk' / 'ndk'):
        if base.is_dir():
            yield from sorted(base.glob('*'), reverse=True)
            yield base


def find_ndk(explicit):
    if explicit:
        return Path(explicit)
    for path in candidates():
        if path and (path / 'toolchains' / 'llvm' / 'prebuilt').is_dir():
            return path
    return None


def find_clang(ndk):
    prebuilt = sorted((ndk / 'toolchains' / 'llvm' / 'prebuilt').glob('*'))
    for base in prebuilt:
        for name in ('aarch64-linux-android33-clang.cmd',
                     'aarch64-linux-android33-clang.exe',
                     'aarch64-linux-android33-clang'):
            path = base / 'bin' / name
            if path.is_file():
                return path
        for name in ('clang.exe', 'clang'):
            path = base / 'bin' / name
            if path.is_file():
                return path
    return None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--ndk')
    parser.add_argument('--output', default=str(HERE / 'fgpctl'))
    args = parser.parse_args()

    ndk = find_ndk(args.ndk)
    if not ndk:
        parser.error('Android NDK not found. Set ANDROID_NDK_HOME or pass --ndk.')
    clang = find_clang(ndk)
    if not clang:
        parser.error(f'no aarch64 clang under {ndk}')

    output = Path(args.output)
    sources = [HERE / 'main.c', HERE / 'parse.c']
    cmd = [
        str(clang), '--target=aarch64-linux-android33', '-static', '-O2',
        '-g0', '-Wl,-s', '-std=gnu11', '-Wall', '-Wextra', '-I', str(INCLUDE),
        '-o', str(output),
    ] + [str(s) for s in sources]
    print(' '.join(cmd))
    subprocess.run(cmd, check=True)
    data = output.read_bytes()
    print(f'{output}  sha256={hashlib.sha256(data).hexdigest()}  size={len(data)}')
    return 0


if __name__ == '__main__':
    sys.exit(main())