# Build and run environment for udp-bench-riot: RIOT (native32, native64,
# nrf52840dk), lwIP in the femto-container (pkg/virtwip: clang/LLVM 21 for
# the eBPF image), the benchmark server and the sweep. The sources are not in
# the image: ./virtwip-docker mounts the workspace (the directory holding
# RIOT/, femto-container/, lwip/ and udp-bench-riot/) at its host path.
#
# Same toolchain as the development host: Ubuntu 26.04, clang/LLVM 21,
# arm-none-eabi-gcc 14.2 with newlib, gcc 15 with multilib (native32).
FROM ubuntu:26.04

ARG DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential gcc-multilib g++-multilib libc6-dev-i386 \
        gcc-arm-none-eabi libnewlib-arm-none-eabi libstdc++-arm-none-eabi-newlib \
        clang-21 llvm-21 \
        gdb-multiarch openocd \
        python3 python3-venv \
        git make unzip curl ca-certificates xxd file bsdextrautils \
        iproute2 iputils-ping \
        libusb-1.0-0 libudev1 locales \
    && rm -rf /var/lib/apt/lists/*

# The build depends on the locale: make's $(wildcard) sorts by strcoll(), so
# pkg/virtwip links the VM sources in locale order (en_US: ip6_addr.c before
# ip6.c, C: after), which moves code and data in the image and the firmware.
# en_US.UTF-8 as on the development host gives byte-identical binaries.
RUN sed -i 's/^# *\(en_US.UTF-8 UTF-8\)/\1/' /etc/locale.gen && locale-gen
ENV LANG=en_US.UTF-8

# pkg/virtwip calls clang, llc and opt unversioned and llvm-link-21
RUN ln -s /usr/bin/clang-21 /usr/local/bin/clang \
 && ln -s /usr/bin/llc-21 /usr/local/bin/llc \
 && ln -s /usr/bin/opt-21 /usr/local/bin/opt

# pyelftools: femto's gen_embpf.py (virtwip image); pyserial, pexpect, psutil:
# RIOT's terminal and test tooling; PyYAML: run_memory.py
# 1: also the packages of analysis/requirements.txt (Jupyter, polars, ...).
# Declared here, not at the top: a build argument is part of the cache key of
# every RUN after it, the toolchain layers above stay shared.
ARG WITH_ANALYSIS=0
COPY requirements-riot.txt /tmp/requirements-riot.txt
COPY udp-bench-riot/analysis/requirements.txt /tmp/requirements-analysis.txt
RUN python3 -m venv /opt/riotvenv \
 && /opt/riotvenv/bin/pip install --no-cache-dir -r /tmp/requirements-riot.txt \
 && if [ "$WITH_ANALYSIS" = 1 ]; then \
        /opt/riotvenv/bin/pip install --no-cache-dir -r /tmp/requirements-analysis.txt; \
    fi
ENV PATH=/opt/riotvenv/bin:$PATH

# The container runs with the host user's uid (bind-mounted sources keep
# their owner); HOME must be writable for any uid.
RUN mkdir -m 1777 /home/virtwip
ENV HOME=/home/virtwip

COPY entrypoint.sh /usr/local/bin/virtwip-entrypoint
ENTRYPOINT ["/usr/local/bin/virtwip-entrypoint"]
CMD ["bash"]
