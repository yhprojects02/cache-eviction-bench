FROM gcc:13-bookworm AS builder
WORKDIR /src

COPY src ./src
COPY tests ./tests
COPY Makefile ./

RUN mkdir -p /out && g++ -std=c++20 -O2 -Wall -Wextra -pthread -static-libstdc++ -static-libgcc -o /out/cache-eviction-bench src/main.cpp

FROM debian:bookworm-slim AS runner
WORKDIR /app
COPY --from=builder /out/cache-eviction-bench /app/cache-eviction-bench
COPY web ./web

ENV PORT=8080
ENV WEB_DIR=/app/web
EXPOSE 8080
CMD ["/app/cache-eviction-bench"]
