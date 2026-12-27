FROM ubuntu:26.04
RUN apt-get update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        libsqlite3-dev ca-certificates nlohmann-json3-dev python3 python3-pil \
        git clang g++ cmake ninja-build \
        libsdl3-dev libpipewire-0.3-dev libsndfile1-dev libegl-dev libgles-dev libglx-dev libgl-dev \
        libx11-dev xvfb xauth libgl1-mesa-dri libegl-mesa0 libxcb1-dev libcairo2-dev \
        libavformat-dev libavcodec-dev libavutil-dev libswscale-dev libgtest-dev \
        liblua5.4-dev libpng-dev pkg-config libfreetype-dev libfontconfig-dev \
        libharfbuzz-dev fonts-noto-cjk fonts-dejavu-core \
    && rm -rf /var/lib/apt/lists/*
