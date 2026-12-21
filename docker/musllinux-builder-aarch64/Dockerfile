FROM quay.io/pypa/musllinux_1_2_aarch64@sha256:8f1ab723cbb01b40f4be5573a9d27fb342a8f320b8321125d4f55c6c16e33673

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
