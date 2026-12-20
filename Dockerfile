# ============================================================
#  Stage 1 — builder
#  Installs dependencies via vcpkg and compiles the bot.
# ============================================================
FROM ubuntu:22.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive

# System packages
RUN apt-get update && apt-get install -y --no-install-recommends \
        git cmake ninja-build g++ pkg-config \
        libssl-dev libcurl4-openssl-dev \
        zip unzip curl ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# vcpkg
RUN git clone --depth 1 https://github.com/microsoft/vcpkg.git /vcpkg \
    && /vcpkg/bootstrap-vcpkg.sh -disableMetrics

ENV VCPKG_ROOT=/vcpkg

# Install C++ dependencies (cached layer unless vcpkg.json changes)
RUN /vcpkg/vcpkg install tgbot-cpp curl nlohmann-json openssl \
        --triplet x64-linux

WORKDIR /src
COPY CMakeLists.txt main.cpp voices.json ./

RUN cmake -B build -S . \
        -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE=/vcpkg/scripts/buildsystems/vcpkg.cmake \
        -DVCPKG_TARGET_TRIPLET=x64-linux \
        -G Ninja \
    && cmake --build build --config Release

# ============================================================
#  Stage 2 — runtime
#  Minimal image: only the binary + voices.json.
# ============================================================
FROM ubuntu:22.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

# Runtime libs only (no dev headers)
RUN apt-get update && apt-get install -y --no-install-recommends \
        libssl3 libcurl4 ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY --from=builder /src/build/tts_bot  ./tts_bot
COPY --from=builder /src/voices.json    ./voices.json

# Environment variables — supply at runtime (Railway variables or --env)
ENV BOT_TOKEN=""
ENV ELEVENLABS_API_KEY=""

CMD ["./tts_bot"]
