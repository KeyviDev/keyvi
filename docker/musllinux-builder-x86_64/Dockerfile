FROM quay.io/pypa/musllinux_1_2_x86_64@sha256:2454dbb78e7ce3bc46ecdaf503d16b54cf01b334b2b445e1d323d8b86be48894

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
