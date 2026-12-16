FROM quay.io/pypa/musllinux_1_2_aarch64@sha256:c32dae7865a1962ed35654bd0d001f75c2414cc8220c6f3cd6067633b69a3df6

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
