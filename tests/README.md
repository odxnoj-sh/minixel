# Regression tests

Host models, compiler checks and native QEMU integration tests. These are
not runtime components. Some host-model helpers are also used to validate
ports during the build.

From the repository root:

    make hosttest
    make test
    python3 tests/mxnonnetgate.py --jobs 4 --final --miniz --miniz-source /path/to/miniz-3.0.2

QEMU is required for native acceptance. Host-only results are not guest
results.
