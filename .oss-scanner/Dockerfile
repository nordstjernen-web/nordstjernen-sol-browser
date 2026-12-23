# Builds Nordstjernen Sol for the OSS Scanner: an ordinary debug-info build in builddir/ and an AddressSanitizer build in builddir-asan/.
FROM ubuntu:26.04
ENV DEBIAN_FRONTEND=noninteractive \
    LANG=C.UTF-8 \
    CC=clang \
    CXX=clang++ \
    PATH=/root/.cargo/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
RUN apt-get update && apt-get install -y --no-install-recommends \
      ca-certificates curl git python3 file gdb ripgrep \
      build-essential clang llvm pkg-config meson ninja-build \
      libgtk-4-dev libepoxy-dev libcurl4-openssl-dev libssl-dev \
      libuchardet-dev libpsl-dev libsqlite3-dev libseccomp-dev \
      libwebp-dev libavif-dev libjxl-dev libsdl3-dev glslang-dev \
      libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libswresample-dev \
      libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
      fonts-dejavu-core fontconfig \
    && rm -rf /var/lib/apt/lists/*

COPY . /src
WORKDIR /src
RUN sh scripts/ensure-rust.sh

RUN meson setup builddir --buildtype=debugoptimized -Dlto=false \
      -Dc_args=-fno-omit-frame-pointer \
    && meson compile -C builddir

RUN CC=gcc CXX=g++ meson setup builddir-asan --buildtype=debugoptimized -Dlto=false \
      -Db_sanitize=address -Db_lundef=false \
      -Dc_args=-fno-omit-frame-pointer \
    && meson compile -C builddir-asan

ENV NS_ALLOW_ROOT=1 \
    ASAN_OPTIONS=detect_leaks=0
RUN ./builddir/src/gtk/nordstjernen --headless --dump=text about:start | head -5; \
    bash scripts/dev.sh smoke || echo "WARNING: the smoke run reported failures"
RUN NS_NO_SANDBOX=1 ./builddir-asan/src/gtk/nordstjernen --headless --dump=text \
      file:///src/data/fixtures/basics.html | head -5
