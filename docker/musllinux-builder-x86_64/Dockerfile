FROM quay.io/pypa/musllinux_1_2_x86_64@sha256:3eb2e2af0b4746cdaeb1a12e40bbe9a92162c46453036133c40fb4e233baada2

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
