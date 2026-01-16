FROM almalinux:9 AS build

RUN dnf update -y && \
    dnf install -y \
    gcc-c++ \
    cmake \
    make \
    git \
    curl \
    && dnf clean all

WORKDIR /app

# Установить standalone Asio (только заголовки) в системную include-директорию
# Структура архива: asio-asio-<версия>/asio/include/asio/...
# Нам нужно, чтобы в /usr/local/include лежали файлы:
#   /usr/local/include/asio.hpp
#   /usr/local/include/asio/detail/config.hpp
RUN curl -L https://github.com/chriskohlhoff/asio/archive/asio-1-36-0.tar.gz | \
    tar -xz && \
    cp    asio-asio-1-36-0/asio/include/asio.hpp /usr/local/include/ && \
    cp -r asio-asio-1-36-0/asio/include/asio     /usr/local/include/ && \
    rm -rf asio-asio-1-36-0

COPY . .

RUN make build

FROM almalinux:9 AS production

RUN dnf update -y && \
    dnf clean all

COPY --from=build /app/build/socks5_server /usr/local/bin/socks5_server

EXPOSE 1080

ENTRYPOINT ["socks5_server"]