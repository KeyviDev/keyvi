FROM quay.io/pypa/musllinux_1_2_aarch64@sha256:7d5d2e0dea0621ba2d623a0ddf04d442892d67aeb04e2178b5579ed676dd80b0

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
