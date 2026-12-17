FROM ubuntu:24.04

# Prevent interactive prompts during package install
ARG DEBIAN_FRONTEND=noninteractive

# Install system packages
RUN apt-get update && apt-get install -y \
    sudo \
    curl \
    clang-20 \
    llvm-20 \
    libclang-rt-20-dev-wasm32 \
    lld-20 \
    clang-14 \
    libclang-14-dev \
    llvm-14 \
    llvm-14-dev \
    make \
    gcc-multilib \
    python3 \
    python3-pip \
    wget \
    unzip \
    git \
    openocd \
    gdb-multiarch \
    esptool \
    podman-docker \
    clangd \
    cmake \
    libssl-dev \
    pkg-config \
    gcc-arm-none-eabi \
    picocom \
    xxd \
    fonts-liberation \
    && rm -rf /var/lib/apt/lists/*

# There already is a ubuntu user -> give it sudo rights
RUN echo "ubuntu ALL=(ALL) NOPASSWD:ALL" >> /etc/sudoers
# Serial port of the board (/dev/ttyACM0) without sudo
RUN usermod -aG dialout ubuntu
RUN update-alternatives --install /usr/bin/clang clang /usr/bin/clang-14 100  --slave /usr/bin/clang++ clang++ /usr/bin/clang++-14

# Switch to the ubuntu user
USER ubuntu
ENV HOME=/home/ubuntu
ENV CARGO_HOME=/home/ubuntu/.cargo
ENV RUSTUP_HOME=/home/ubuntu/.rustup
ENV PATH=/home/ubuntu/.cargo/bin:/home/ubuntu/.local/bin:$PATH

# Install Rust toolchain as non-root user
RUN curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y --default-toolchain 1.90.0
RUN rustup target add thumbv7em-none-eabihf \
    && cargo install c2rust --git https://github.com/immunant/c2rust --tag v0.19.0 --locked \
    && cargo install rustfilt

# One rust dependency needs clang-14, form now on we use clang-20
RUN sudo update-alternatives --install /usr/bin/clang clang /usr/bin/clang-20 200  --slave /usr/bin/clang++ clang++ /usr/bin/clang++-20

WORKDIR /artifacts

COPY requirements.txt /requirements.txt

RUN pip install --user --ignore-installed --break-system-packages -r /requirements.txt

# Claude Code (native installer, installs to ~/.local/bin). Its settings and
# login live in CLAUDE_CONFIG_DIR, a named volume in docker-compose.yml, so
# they survive `docker compose run --rm`. The directory is created here so the
# volume starts out owned by ubuntu. No auto-updates: the image stays as built,
# rebuild it to update.
ENV CLAUDE_CONFIG_DIR=/home/ubuntu/.claude
ENV DISABLE_AUTOUPDATER=1
RUN curl -fsSL https://claude.ai/install.sh | bash \
    && mkdir -p $CLAUDE_CONFIG_DIR

CMD ["/bin/bash"]
