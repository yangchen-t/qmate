FROM alpine:3.20 AS build

ARG ALPINE_MIRROR=https://dl-cdn.alpinelinux.org
RUN sed -i "s|https://dl-cdn.alpinelinux.org|${ALPINE_MIRROR}|g" /etc/apk/repositories

# Runtime libraries (also needed at link time).
RUN apk add --no-cache \
	libevent \
	libssh \
	msgpack-c \
	ncurses-libs \
	openssl \
	zlib

# Build toolchain.
RUN apk add --no-cache \
	autoconf \
	automake \
	cmake \
	g++ \
	gcc \
	git \
	libevent-dev \
	linux-headers \
	make \
	msgpack-c-dev \
	ncurses-dev \
	openssl-dev \
	pkgconf \
	zlib-dev \
	libssh-dev

WORKDIR /src/qmate
COPY . .

RUN set -ex; \
	./build.sh release --prefix=/usr; \
	make install

### Minimal run-time image
FROM alpine:3.20

ARG ALPINE_MIRROR=https://dl-cdn.alpinelinux.org
RUN sed -i "s|https://dl-cdn.alpinelinux.org|${ALPINE_MIRROR}|g" /etc/apk/repositories

RUN apk add --no-cache \
	bash \
	gdb \
	libevent \
	libssh \
	msgpack-c \
	ncurses-libs \
	openssl \
	zlib

COPY --from=build /usr/bin/qmate-ssh-server /usr/bin/

# TODO not run as root. Instead, use capabilities.

COPY docker/docker-entrypoint.sh /usr/local/bin

EXPOSE 2200
ENTRYPOINT ["docker-entrypoint.sh"]
