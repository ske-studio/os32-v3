# syntax=docker/dockerfile:1
FROM ubuntu:24.04@sha256:b7521181b30c566b297c6b60a0a59124213353c05552c67c76285ffef2866486 AS ubuntu

# Bootstrap TLS with public roots from a checksum-pinned Ubuntu archive.
# Only the certificates are read. The deb never enters a runtime layer.
FROM scratch AS roots
ADD --checksum=sha256:f7025ab9b24cd73215510931037b02d6960d89584d0d00afba81851abdbe6ef1 https://snapshot.ubuntu.com/ubuntu/20261120T235959Z/pool/main/c/ca-certificates/ca-certificates_20260223_all.deb /roots.deb

FROM ubuntu AS packages
RUN --mount=type=bind,source=tools/ci/image/apt.txt,target=/tmp/packages \
    --mount=type=bind,source=tools/ci/image/notice.py,target=/tmp/notice.py \
    --mount=type=bind,from=roots,source=/roots.deb,target=/tmp/roots.deb \
    --mount=type=bind,source=tools/ci/image/install-packages.sh,target=/tmp/install-packages.sh \
    --mount=type=tmpfs,target=/transaction \
    bash /tmp/install-packages.sh

FROM packages AS builder
RUN apt-get -o Acquire::Retries=8 update --error-on=any && DEBIAN_FRONTEND=noninteractive apt-get -o Acquire::Retries=8 install -y --no-install-recommends libgmp-dev libmpfr-dev libmpc-dev texinfo bison flex
WORKDIR /src
COPY tools/ci/build_cross.sh tools/ci/build_cross_ppc.sh tools/ci/
COPY tools/check_nano_inputs.py tools/check_nano_inputs_target.py tools/fetch_fonts.py tools/
COPY sdk/allocator/nano_inputs.json sdk/allocator/nano.LICENSE sdk/allocator/
COPY requirements.txt rust-toolchain.toml ./
COPY tools/ci/image/Dockerfile tools/ci/image/notice.py tools/ci/image/build.sh tools/ci/image/
ARG REVISION
RUN bash tools/ci/image/build.sh

# Record the pinned base and the result of the isolated signed apt transaction
# before any builder output or runtime layer is added. Export to the runner only.
FROM builder AS inventories
RUN --mount=type=bind,from=ubuntu,source=/,target=/base \
    find /base -printf '/%P\n' > /tmp/base-paths

FROM scratch AS inventory
COPY --from=inventories /tmp/base-paths /base-paths
COPY --from=packages /usr/share/doc/os32-ci/apt-changes.gz /apt-changes.gz
COPY --from=builder /tmp/tool-paths /tool-paths

FROM packages AS runtime
ARG REVISION
LABEL org.opencontainers.image.source="https://github.com/ske-studio/os32-v3" org.opencontainers.image.revision=$REVISION
ENV RUSTUP_HOME=/opt/rustup PATH=/opt/venv/bin:/opt/cargo/bin:/opt/cross/bin:${PATH}
COPY --from=builder /opt/cargo/bin /opt/cargo/bin
COPY --from=builder /opt/cross /opt/cross
COPY --from=builder /opt/cross-ppc /opt/cross-ppc
COPY --from=builder /opt/os32/fonts/Inconsolata-OFL.txt /opt/os32/fonts/Inconsolata-OFL.txt
COPY --from=builder /opt/os32/fonts/Inconsolata-Regular.ttf /opt/os32/fonts/Inconsolata-Regular.ttf
COPY --from=builder /opt/os32/fonts/JF-Dot-Shinonome16-LICENSE.txt /opt/os32/fonts/JF-Dot-Shinonome16-LICENSE.txt
COPY --from=builder /opt/os32/fonts/JF-Dot-Shinonome16.ttf /opt/os32/fonts/JF-Dot-Shinonome16.ttf
COPY --from=builder /opt/rustup /opt/rustup
COPY --from=builder /opt/venv /opt/venv
COPY --from=builder /usr/local/bin/ccache /usr/local/bin/ccache
COPY --from=builder /usr/share/doc/os32-ci/NOTICE /usr/share/doc/os32-ci/NOTICE
