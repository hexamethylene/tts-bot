# ============================================================
#  Stage 1 — builder (apt only, no vcpkg)
# ============================================================
FROM ubuntu:22.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        git cmake g++ make pkg-config \
        libssl-dev libcurl4-openssl-dev \
        libboost-system-dev libboost-filesystem-dev \
        nlohmann-json3-dev ca-certificates \
    && rm -rf /var/lib/apt/lists/*

# Build tgbot-cpp from source (no vcpkg needed)
RUN git clone --depth 1 https://github.com/reo7sp/tgbot-cpp.git /tgbot-cpp \
    && cmake -B /tgbot-cpp/build -S /tgbot-cpp \
        -DCMAKE_BUILD_TYPE=Release \
    && cmake --build /tgbot-cpp/build --parallel $(nproc) \
    && cmake --install /tgbot-cpp/build

WORKDIR /src
COPY CMakeLists_apt.txt CMakeLists.txt
COPY main.cpp voices.json ./

RUN cmake -B build -S . -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build --parallel $(nproc)

# ============================================================
#  Stage 2 — runtime
# ============================================================
FROM ubuntu:22.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        libssl3 libcurl4 libboost-system1.74.0 ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY --from=builder /src/build/tts_bot ./tts_bot
COPY --from=builder /src/voices.json   ./voices.json

ENV BOT_TOKEN=""
ENV ELEVENLABS_API_KEY=""

CMD ["./tts_bot"]
