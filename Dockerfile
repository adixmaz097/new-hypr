# =============================================================================
# Stage 1: Compile native C++20 `mouse` binary
# =============================================================================
FROM alpine:3.20 AS builder

RUN apk add --no-cache g++ make linux-headers

WORKDIR /src
COPY Makefile ./
COPY include ./include
COPY src ./src
COPY tests ./tests

RUN make all test && strip mouse

# =============================================================================
# Stage 2: Minimal ~10 MB Production Runtime (vs ~700 MB legacy JVM/Solr image)
# =============================================================================
FROM alpine:3.20

RUN apk add --no-cache libstdc++ libgcc ca-certificates wget \
    && adduser -D -h /app mouse \
    && mkdir -p /data && chown -R mouse:mouse /app /data

WORKDIR /app
COPY --from=builder /src/mouse /app/mouse
COPY web /app/web

USER mouse
VOLUME ["/data"]
EXPOSE 8080 8088

HEALTHCHECK --interval=30s --timeout=3s --start-period=3s --retries=3 \
  CMD wget -qO- http://127.0.0.1:8080/api/stats >/dev/null || exit 1

ENTRYPOINT ["/app/mouse"]
CMD ["--single", "--bind", "0.0.0.0", "--port", "8080", "--data-dir", "/data"]
