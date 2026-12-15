#!/bin/sh
if test -z "$PYTHON3"; then
    exit 77
fi
for test in "$srcdir"/test_cli.py "$srcdir"/test_*_cli.py; do
    LC_ALL=C "$PYTHON3" "$test" "$IZUMI_BINARY" || exit $?
done
