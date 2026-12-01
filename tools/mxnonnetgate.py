#!/usr/bin/env python3
"""Non-network integration gate. Never report skipped tests as PASS."""
import argparse
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
HOST = ('mxabi29test', 'mxlibctest', 'mxapitest', 'mxapi2test', 'mxapi3test',
        'mxapi4test', 'mxflocktest', 'mxpolltest', 'mxcredentialtest',
        'mxregextest', 'mxttytest', 'mxnonnettest', 'mxfoundationtest',
        'mxstdiotest', 'mxmathmoretest', 'mxmemstreamtest', 'mxkernelvfstest',
        'mxlibc73test', 'mxinit73test', 'mxsetjmptest', 'mxlastlibctest',
        'mxprovenancetest', 'mxshredirtest', 'mxclocktest')
GUEST = ('mxapiguesttest', 'mxapi2guesttest', 'mxapi3guesttest',
         'mxapi4guesttest', 'mxapi5guesttest', 'mxnonnetguesttest',
         'mxfoundationguesttest', 'mxkernelguesttest', 'mxlibc73guesttest')


def run(*cmd):
    print('\n+', *cmd, flush=True)
    subprocess.run(cmd, cwd=ROOT, check=True)


def py(name, *args):
    run(sys.executable, str(ROOT / 'tools' / f'{name}.py'), *args)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--host-only', action='store_true')
    p.add_argument('--jobs', type=int, default=4)
    p.add_argument('--cycles', type=int, default=1)
    p.add_argument('--miniz', action='store_true')
    p.add_argument('--skip-baseline', action='store_true',
                   help='skip the SBASE_DEFAULT=0 guest pass (partial gate)')
    a = p.parse_args()
    if not 1 <= a.jobs <= 32 or not 1 <= a.cycles <= 20:
        p.error('jobs: 1..32; cycles: 1..20')
    if not a.host_only and not shutil.which('qemu-system-i386'):
        raise SystemExit('QEMU missing; full integration gate NOT RUN. Use --host-only for partial verification.')
    start = time.monotonic()
    make = ('make', f'-j{a.jobs}')
    run('make', 'hosttest')
    for name in HOST:
        py(name)
    py('mxports', '--only', 'sbase', '--output-dir', 'build/sbase')
    run(*make, 'SBASE_SMOKE=1', 'sbase-all')
    py('mxbase_alltest')
    py('mxlibc', '--stage', '--replace-sdk')
    if a.host_only:
        run(*make, 'SBASE_DEFAULT=1', 'SBASE_SMOKE=0', 'iso')
        print('HOST-ONLY PASS: native QEMU acceptance NOT RUN; staged miniz binary not rebuilt.')
        return
    # Always restore the default image if a guest test or build fails.
    # If restoration also fails, the exception chain retains both failures.
    try:
        if not a.skip_baseline:
            run(*make, 'SBASE_DEFAULT=0', 'SBASE_SMOKE=0', 'iso')
            for _ in range(a.cycles):
                for name in GUEST:
                    py(name)
        run(*make, 'SBASE_DEFAULT=1', 'SBASE_SMOKE=1', 'iso')
        for _ in range(a.cycles):
            py('mxportssmoketest')
    finally:
        run(*make, 'SBASE_DEFAULT=1', 'SBASE_SMOKE=0', 'iso')
    for _ in range(a.cycles):
        for name in GUEST:
            py(name)
        py('mxportsguesttest', '--default', *(['--miniz'] if a.miniz else []))
    run(*make, 'SBASE_DEFAULT=1', 'SBASE_SMOKE=0', 'test')
    py('mxramtest')
    skipped = []
    if a.skip_baseline:
        skipped.append('original userland guest pass')
    if not a.miniz:
        skipped.append('miniz guest scenarios')
    label = 'PARTIAL integration gate PASS' if skipped else 'Non-network integration gate PASS'
    print(f'{label} in {time.monotonic()-start:.1f}s; '
          f'skipped: {", ".join(skipped) or "none"}; not a POSIX conformance certificate.')


if __name__ == '__main__':
    main()
