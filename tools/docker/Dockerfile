# build with --platform linux/amd64 on apple silicon so the tests use the x86 kernels
FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends \
        g++-13 clang-18 clang-tidy-18 lld-18 llvm-18 libclang-rt-18-dev \
        cmake ninja-build git ca-certificates python3 \
        libxdp-dev libbpf-dev linux-libc-dev pkg-config iproute2 iputils-ping && \
    rm -rf /var/lib/apt/lists/*
