FROM quay.io/pypa/musllinux_1_2_aarch64@sha256:eba0b772603fa4674eff55cd1beb7667ae8823406531527278362ed0329f8e24

RUN \
    apk upgrade --no-cache && \
    apk add --no-cache procps bzip2-dev snappy-dev python3-dev zstd-dev xxhash-dev openssl-dev;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
