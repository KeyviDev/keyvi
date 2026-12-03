FROM quay.io/pypa/musllinux_1_2_x86_64@sha256:5ac31d94cd3fc293482758b7d5fe6f985b10ae53ad35d03668fb2d8eea37082e

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
