FROM almalinux:8 AS build

RUN dnf update -y && \
    dnf install -y \
    gcc-c++ \
    cmake \
    make \
    git \
    && dnf clean all

WORKDIR /app

COPY . .

RUN make build

FROM almalinux:8 AS production

RUN dnf update -y && \
    dnf clean all

COPY --from=build /app/build/socks5_server /usr/local/bin/socks5_server

EXPOSE 1080

ENTRYPOINT ["socks5_server"]