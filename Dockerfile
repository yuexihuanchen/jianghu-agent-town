FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    ca-certificates \
    cmake \
    libgrpc++-dev \
    libgtest-dev \
    libprotobuf-dev \
    libsqlite3-dev \
    nlohmann-json3-dev \
    pkg-config \
    protobuf-compiler \
    protobuf-compiler-grpc \
    python3 \
    python3-pip \
    python3-venv \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY agent/requirements-rpc.txt /app/agent/requirements-rpc.txt
RUN python3 -m venv /app/.venv \
    && /app/.venv/bin/pip install --no-cache-dir --upgrade pip \
    && /app/.venv/bin/pip install --no-cache-dir "grpcio>=1.60" "grpcio-tools>=1.60" "typing-extensions>=4.12"

COPY proto /app/proto
COPY server /app/server
COPY agent /app/agent
COPY data /app/data
COPY scripts /app/scripts
COPY benchmarks /app/benchmarks

RUN cmake -S /app/server -B /app/build/docker-release \
        -DCMAKE_BUILD_TYPE=Release \
        -DPython3_EXECUTABLE=/app/.venv/bin/python \
    && cmake --build /app/build/docker-release -j "$(nproc)"

CMD ["ctest", "--test-dir", "/app/build/docker-release", "--output-on-failure"]
