# The tooling of CI's Linux jobs (.github/workflows/ci.yml): Ubuntu 24.04,
# as on GitHub's ubuntu-24.04-arm runners, with CMake, GCC, Clang and
# Python 3 (and Clang's sanitizer runtimes, which aren't installed with
# it here). Built and used by check.sh.
FROM ubuntu:24.04
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        cmake make gcc clang libclang-rt-18-dev python3 libc6-dev \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /src
