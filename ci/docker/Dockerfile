# ci/docker/Dockerfile — Reproducible CI Container for mdrv
# Owned by Agent 3 (Quality).
# Base image pinned by multi-arch digest matching ci/toolchain-versions.env.
FROM ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391

ARG DEBIAN_FRONTEND=noninteractive
ARG ARM_GCC_RELEASE=15.2.rel1
ARG CMAKE_VERSION=3.31.6
ARG CMAKE_SHA256=5a1133ff103c71eb5120e2cc3de922733e7d8a26a98ae716397e8676adb367bf
ARG LLVM_MAJOR=19

SHELL ["/bin/bash", "-euo", "pipefail", "-c"]

# Install base host compilers, static analyzers, docs, and Python runtime.
# Uses Ubuntu 24.04 universe/main repositories; exact version alignment is checked
# post-install by tools/check_tool_versions.py.
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates \
    curl \
    xz-utils \
    git \
    gnupg \
    lsb-release \
    software-properties-common \
    build-essential \
    gcc \
    g++ \
    ninja-build \
    cppcheck \
    doxygen \
    graphviz \
    openocd \
    shellcheck \
    python3 \
    python3-venv \
    python3-pip \
    && rm -rf /var/lib/apt/lists/*

# Install pinned LLVM major (clang, clang-tidy, clang-format, llvm-cov) from apt.llvm.org
RUN curl -fsSL https://apt.llvm.org/llvm-snapshot.gpg.key \
      | gpg --dearmor -o /usr/share/keyrings/llvm-archive-keyring.gpg \
    && echo "deb [signed-by=/usr/share/keyrings/llvm-archive-keyring.gpg] http://apt.llvm.org/noble/ llvm-toolchain-noble-${LLVM_MAJOR} main" \
      > /etc/apt/sources.list.d/llvm.list \
    && apt-get update \
    && apt-get install -y --no-install-recommends \
      "clang-${LLVM_MAJOR}" \
      "clang-tools-${LLVM_MAJOR}" \
      "clang-tidy-${LLVM_MAJOR}" \
      "clang-format-${LLVM_MAJOR}" \
      "llvm-${LLVM_MAJOR}" \
    && ln -sf "/usr/bin/clang-${LLVM_MAJOR}" /usr/local/bin/clang \
    && ln -sf "/usr/bin/clang++-${LLVM_MAJOR}" /usr/local/bin/clang++ \
    && ln -sf "/usr/bin/clang-tidy-${LLVM_MAJOR}" /usr/local/bin/clang-tidy \
    && ln -sf "/usr/bin/clang-format-${LLVM_MAJOR}" /usr/local/bin/clang-format \
    && ln -sf "/usr/bin/run-clang-tidy-${LLVM_MAJOR}" /usr/local/bin/run-clang-tidy \
    && ln -sf "/usr/bin/llvm-cov-${LLVM_MAJOR}" /usr/local/bin/llvm-cov \
    && rm -rf /var/lib/apt/lists/*

# Install pinned CMake with SHA-256 verification
RUN arch="$(uname -m)" \
    && if [ "${arch}" != "x86_64" ]; then \
         echo "Unsupported architecture for prebuilt CMake SHA check: ${arch}" >&2; \
         exit 1; \
       fi \
    && curl -fsSLO "https://github.com/Kitware/CMake/releases/download/v${CMAKE_VERSION}/cmake-${CMAKE_VERSION}-linux-x86_64.tar.gz" \
    && echo "${CMAKE_SHA256}  cmake-${CMAKE_VERSION}-linux-x86_64.tar.gz" | sha256sum -c - \
    && tar -xzf "cmake-${CMAKE_VERSION}-linux-x86_64.tar.gz" -C /opt \
    && ln -sf "/opt/cmake-${CMAKE_VERSION}-linux-x86_64/bin/cmake" /usr/local/bin/cmake \
    && ln -sf "/opt/cmake-${CMAKE_VERSION}-linux-x86_64/bin/ctest" /usr/local/bin/ctest \
    && rm -f "cmake-${CMAKE_VERSION}-linux-x86_64.tar.gz"

# Install pinned Arm GNU Toolchain with official SHA-256 verification
RUN arch="$(uname -m)" \
    && if [ "${arch}" != "x86_64" ]; then \
         echo "Unsupported architecture for Arm GNU Toolchain archive: ${arch}" >&2; \
         exit 1; \
       fi \
    && base_url="https://developer.arm.com/-/media/Files/downloads/gnu/${ARM_GCC_RELEASE}/binrel" \
    && tarball="arm-gnu-toolchain-${ARM_GCC_RELEASE}-x86_64-arm-none-eabi.tar.xz" \
    && curl -fsSLO "${base_url}/${tarball}" \
    && curl -fsSLO "${base_url}/${tarball}.sha256asc" \
    && grep -E "^[0-9a-f]{64}[[:space:]]+${tarball}$" "${tarball}.sha256asc" | sha256sum -c - \
    && tar -xJf "${tarball}" -C /opt \
    && ln -sf "/opt/arm-gnu-toolchain-${ARM_GCC_RELEASE}-x86_64-arm-none-eabi/bin/"arm-none-eabi-* /usr/local/bin/ \
    && rm -f "${tarball}" "${tarball}.sha256asc"

# Install pinned Python quality tools in dedicated venv
COPY ci/requirements-tools.txt /tmp/requirements-tools.txt
RUN python3 -m venv /opt/mdrv-venv \
    && /opt/mdrv-venv/bin/pip install --no-cache-dir --upgrade pip==25.3 \
    && /opt/mdrv-venv/bin/pip install --no-cache-dir -r /tmp/requirements-tools.txt \
    && rm -f /tmp/requirements-tools.txt

ENV PATH="/opt/mdrv-venv/bin:/usr/local/bin:${PATH}"

# Run as non-root user; no source code or secrets baked into image
RUN groupadd --gid 1000 mdrv \
    && useradd --uid 1000 --gid 1000 --create-home --shell /bin/bash mdrv

USER mdrv
WORKDIR /workspace
