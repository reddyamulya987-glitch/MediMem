# Multi-stage Docker build for MediMem (Pure C OS Paging Web Server)
FROM gcc:13-bookworm AS builder
WORKDIR /app
COPY main.c .
RUN gcc -O2 -Wall -Wextra main.c -o medimem

FROM debian:bookworm-slim
WORKDIR /app
COPY --from=builder /app/medimem ./medimem
# Keep main.c in the runtime container so /code and /download serve the real C source
COPY main.c ./main.c

ENV PORT=8080
EXPOSE 8080

CMD ["./medimem"]
