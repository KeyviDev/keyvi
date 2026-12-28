FROM quay.io/pypa/musllinux_1_2_x86_64@sha256:5fdd4aec2d1a380ca260a4de3be54caefd5630548d7c1cf1fdeec3d9226d9d7e

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
