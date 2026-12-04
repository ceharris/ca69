#!/bin/sh
# Run CI's Linux jobs (.github/workflows/ci.yml) on a commit, in Docker:
# GCC, Clang, and Clang with ASan and UBSan, each configured with
# -DCA69_WERROR=ON, built and tested; the developer tools' check; and
# the VS Code extension's job (.github/workflows/vscode.yml), whose
# packages npm fetches, so it needs the network.
# For when GitHub's CI can't run (an outage, say).
#
#     tools/linux-ci/check.sh [REF]      (default: HEAD)
#     tools/linux-ci/check.sh --release [REF]
#
# --release runs the release check's jobs instead
# (.github/workflows/release-check.yml): GCC and Clang, each in a
# Release and a RelWithDebInfo build, with -DCA69_WERROR=ON, built and
# tested. Optimizing builds warn where Debug builds don't.
#
# The image has pandoc, but only the GCC job has it in CI, so the other
# jobs here are configured with -DCA69_MAN=OFF, leaving out the man
# pages, as CI's do.
#
# The committed tree of REF is built (uncommitted changes are not), in a
# new container from the image ca69-linux-ci, which is built from the
# Dockerfile here the first time (or with --rebuild). Docker must be
# running. GitHub's runners are ARM64; this runs on the host's
# architecture.
set -eu
IMAGE=ca69-linux-ci
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(cd "$HERE/../.." && pwd)
REBUILD=0
RELEASE=0
while [ $# -gt 0 ]; do
    case $1 in
        --rebuild) REBUILD=1 ;;
        --release) RELEASE=1 ;;
        -*) echo "usage: $0 [--rebuild] [--release] [REF]" >&2; exit 2 ;;
        *) break ;;
    esac
    shift
done
if [ $REBUILD = 1 ] || ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
    docker build -t "$IMAGE" "$HERE"
fi
REF=${1:-HEAD}
echo "Checking $(git -C "$REPO" log --oneline -1 "$REF")"
git -C "$REPO" archive "$REF" | docker run --rm -i --cap-add SYS_PTRACE -e RELEASE=$RELEASE "$IMAGE" sh -c '
set -e
tar x
status=0
jobs=0
job() {
    name=$1; cc=$2; shift 2
    jobs=$((jobs + 1))
    echo "== $name"
    rm -f build.log test.log
    if CC=$cc cmake -S . -B "build-$jobs" -DCA69_WERROR=ON "$@" >/dev/null &&
       cmake --build "build-$jobs" --parallel >build.log 2>&1 &&
       ctest --test-dir "build-$jobs" --output-on-failure \
             --parallel 4 >test.log 2>&1; then
        grep "tests passed" test.log
    else
        status=1
        tail -n 40 build.log test.log 2>/dev/null || true
    fi
}
if [ "$RELEASE" = 1 ]; then
    job "GCC Release" gcc -DCMAKE_BUILD_TYPE=Release -DCA69_MAN=OFF
    job "GCC RelWithDebInfo" gcc -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCA69_MAN=OFF
    job "Clang Release" clang -DCMAKE_BUILD_TYPE=Release -DCA69_MAN=OFF
    job "Clang RelWithDebInfo" clang -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCA69_MAN=OFF
    exit $status
fi
job "Linux GCC" gcc
job "Linux Clang" clang -DCA69_MAN=OFF
job "Linux Clang ASan+UBSan" clang -DCA69_SANITIZE=ON -DCA69_MAN=OFF
echo "== Developer tools"
if python3 -m py_compile tools/golden.py && python3 tools/golden.py --help >/dev/null &&
   python3 -m py_compile tools/manual-pdf.py && python3 tools/manual-pdf.py --help >/dev/null &&
   python3 -m py_compile tools/provenance.py && python3 tools/provenance.py --help >/dev/null; then
    echo "ok"
else
    status=1
fi
echo "== VS Code extension"
if (cd editors/vscode && npm ci --no-audit --no-fund >npm.log 2>&1 &&
    npm test >>npm.log 2>&1 && npm run package >>npm.log 2>&1); then
    echo "ok"
else
    status=1
    tail -n 40 editors/vscode/npm.log
fi
exit $status
'
