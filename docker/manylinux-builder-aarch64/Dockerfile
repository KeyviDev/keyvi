FROM quay.io/pypa/manylinux_2_28_aarch64@sha256:e54f92a88be36c7a085264875afa7d21251f20dd9dccc9e2fbddaa554f45ba82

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
