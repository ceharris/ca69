# The tooling of CI's Linux jobs (.github/workflows/ci.yml): Ubuntu 24.04,
# as on GitHub's ubuntu-24.04-arm runners, with CMake, GCC, Clang and
# Python 3 (and Clang's sanitizer runtimes, which aren't installed with
# it here), and pandoc, which CI's GCC job installs; and Node.js 22, for the VS Code extension
# (.github/workflows/vscode.yml), taken from the Node.js image, since
# Ubuntu's is too old. Built and used by check.sh.
FROM node:22-bookworm-slim AS node
FROM ubuntu:24.04
COPY --from=node /usr/local/bin/node /usr/local/bin/
COPY --from=node /usr/local/lib/node_modules /usr/local/lib/node_modules
RUN ln -s ../lib/node_modules/npm/bin/npm-cli.js /usr/local/bin/npm \
 && ln -s ../lib/node_modules/npm/bin/npx-cli.js /usr/local/bin/npx
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        cmake make gcc clang libclang-rt-18-dev python3 libc6-dev pandoc \
        ca-certificates \
 && rm -rf /var/lib/apt/lists/*
WORKDIR /src
