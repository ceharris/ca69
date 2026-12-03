#!/bin/sh
# Run CI's Linux jobs (.github/workflows/ci.yml) on a commit, in Docker:
# GCC, Clang, and Clang with ASan and UBSan, each configured with
# -DCA69_WERROR=ON, built and tested; the developer tools' check; and
# the VS Code extension's job (.github/workflows/vscode.yml), whose
# packages npm fetches, so it needs the network.
# For when GitHub's CI can't run (its budget spent, say).
#
#     tools/linux-ci/check.sh [REF]      (default: HEAD)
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
if [ "${1:-}" = "--rebuild" ]; then
    docker build -t "$IMAGE" "$HERE"
    shift
elif ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
    docker build -t "$IMAGE" "$HERE"
fi
REF=${1:-HEAD}
echo "Checking $(git -C "$REPO" log --oneline -1 "$REF")"
git -C "$REPO" archive "$REF" | docker run --rm -i --cap-add SYS_PTRACE "$IMAGE" sh -c '
set -e
tar x
status=0
job() {
    name=$1; cc=$2; shift 2
    echo "== $name"
    rm -f build.log test.log
    if CC=$cc cmake -S . -B "build-$cc$#" -DCA69_WERROR=ON "$@" >/dev/null &&
       cmake --build "build-$cc$#" --config Debug --parallel >build.log 2>&1 &&
       ctest --test-dir "build-$cc$#" --build-config Debug --output-on-failure \
             --parallel 4 >test.log 2>&1; then
        grep "tests passed" test.log
    else
        status=1
        tail -n 40 build.log test.log 2>/dev/null || true
    fi
}
job "Linux GCC" gcc
job "Linux Clang" clang
job "Linux Clang ASan+UBSan" clang -DCA69_SANITIZE=ON
echo "== Developer tools"
if python3 -m py_compile tools/golden.py && python3 tools/golden.py --help >/dev/null &&
   python3 -m py_compile tools/manual-pdf.py && python3 tools/manual-pdf.py --help >/dev/null; then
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
