FROM quay.io/pypa/manylinux_2_28_aarch64@sha256:30c76996869faa6f490fd7f77ba3f67a87618addce04f32e7c5ce0e012777b46

RUN \
    yum -y update && \
    yum clean all && \
    yum -y install bzip2-devel snappy-devel xxhash-devel libzstd-devel python3-devel openssl-devel && \
    yum clean all;

COPY --from=scripts . /scripts/
WORKDIR /scripts

RUN ./install_zlib.sh
RUN ./install_boost.sh
RUN ./install_cmake.sh
RUN ./install_ccache.sh
