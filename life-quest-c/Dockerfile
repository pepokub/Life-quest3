# Life Quest: Retire Your Dream - C web server image.
# Build:  docker build -t life-quest .
# Run:    docker run -p 8080:8080 life-quest   then open http://localhost:8080
FROM gcc:13 AS build
WORKDIR /src
COPY Makefile *.c *.h ./
RUN make retire_planner

FROM debian:bookworm-slim
WORKDIR /app
COPY --from=build /src/retire_planner ./retire_planner
COPY web ./web
ENV PORT=8080
EXPOSE 8080
CMD ["./retire_planner", "--serve"]
