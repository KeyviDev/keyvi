FROM quay.io/pypa/musllinux_1_2_aarch64@sha256:7181a1cba349a129528a5c38e6a5444c433817d136af19be11bd634b7a2fbdf6

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
