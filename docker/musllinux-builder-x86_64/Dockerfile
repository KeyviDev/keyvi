FROM quay.io/pypa/musllinux_1_2_x86_64@sha256:a62adf52e11a6fe6ae5e89dab77a417eab03c015f2cc78367b88ae5757f26ec9

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
