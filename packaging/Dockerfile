ARG DISTRO=debian
FROM debian:trixie-slim AS debian
FROM ubuntu:26.04 AS ubuntu
FROM archlinux:base-devel AS arch

FROM ${DISTRO} AS builder
WORKDIR /src
COPY debian/control debian/control
COPY packaging/arch/PKGBUILD packaging/arch/PKGBUILD
SHELL ["/bin/bash", "-ec"]
RUN if command -v pacman >/dev/null; then \
        source packaging/arch/PKGBUILD; \
        pacman -Syu --noconfirm --needed "${depends[@]}" "${makedepends[@]}"; \
    else \
        apt-get update; \
        DEBIAN_FRONTEND=noninteractive apt-get -y --no-install-recommends build-dep ./; \
    fi && useradd -m builder && chown builder /src
COPY --chown=builder:builder . .
USER builder
ARG CMAKE_BUILD_PARALLEL_LEVEL=4
RUN ./tools/package

FROM scratch
COPY --from=builder /src/dist/ /
