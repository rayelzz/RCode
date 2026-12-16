FROM debian:bookworm-slim
RUN apt-get -o Acquire::Retries=4 update && DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=4 install -y --no-install-recommends \
    build-essential cmake git python3 ca-certificates openssh-client openssh-server curl \
    && rm -rf /var/lib/apt/lists/*
