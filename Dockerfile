FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential libsqlite3-dev libncurses-dev ncurses-base \
    python3 python3-pyte iproute2 procps psmisc \
    && rm -rf /var/lib/apt/lists/*
ENV LANG=C.UTF-8 TERM=xterm-256color
WORKDIR /opt/caro
RUN chown 1000:1000 /opt/caro
USER 1000:1000
COPY --chown=1000:1000 Makefile schema.sql ./
COPY --chown=1000:1000 tools/ tools/
COPY --chown=1000:1000 include/ include/
COPY --chown=1000:1000 src/ src/
COPY --chown=1000:1000 tests/ tests/
RUN sed -i 's/\r$//' tests/*.sh tests/extra/*.sh && make -j2 all && ./bin/caro_client --test
CMD ["./bin/caro_server", "-h", "127.0.0.1", "-d", "demo.db"]
