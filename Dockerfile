# Multi-stage build for QuantLib REST pricing service
# Stage 1: build
FROM ubuntu:22.04 AS build
ARG DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake git ca-certificates \
    libquantlib0-dev libboost-all-dev liblua5.3-dev && \
    rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY . /app
RUN rm -rf build CMakeCache.txt CMakeFiles && \
    cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
 && cmake --build build --parallel \
 && ctest --test-dir build --output-on-failure

# Stage 2: runtime (slim)
FROM ubuntu:22.04 AS runtime
ARG DEBIAN_FRONTEND=noninteractive
RUN set -eux; \
    apt-get update; \
    # Try runtime (non-dev) package names first, fall back to -dev if necessary (handles naming diffs across Ubuntu releases)
    if ! apt-get install -y --no-install-recommends \
        libquantlib0 libboost-system1.74.0 libboost-thread1.74.0 liblua5.3-0 ca-certificates curl 2>/dev/null; then \
        apt-get install -y --no-install-recommends libquantlib0-dev libboost-system-dev libboost-thread-dev liblua5.3-0 ca-certificates curl; \
    fi; \
    # Some releases use t64 variant for QuantLib; install if present
    apt-get install -y --no-install-recommends $(apt-cache search -n '^libquantlib0t64$' | awk '{print $1}') || true; \
    update-ca-certificates; \
    apt-get clean; \
    rm -rf /var/lib/apt/lists/*

# Create non-root user
RUN useradd -r -d /srv -s /usr/sbin/nologin app
WORKDIR /srv
COPY --from=build /app/build/pricing_service /usr/local/bin/pricing_service
COPY docker/entrypoint.sh /usr/local/bin/entrypoint.sh
RUN chmod 755 /usr/local/bin/entrypoint.sh && chown app:app /usr/local/bin/pricing_service

USER app
ENV PORT=18080
EXPOSE 18080

HEALTHCHECK --interval=30s --timeout=3s --start-period=10s --retries=3 \
    CMD curl -sf -H 'Content-Type: application/json' -X POST http://localhost:${PORT}/api/v1/price -d '{"instrumentId":"__health__"}' >/dev/null || exit 1

ENTRYPOINT ["/usr/local/bin/entrypoint.sh"]
CMD ["18080"]
