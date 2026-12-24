# Build the AppDir from the tested Debian 13 package, including its runtime plugins.
FROM debian:trixie-slim AS runtime
COPY ray.deb /tmp/ray.deb
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    /tmp/ray.deb patchelf qt6-image-formats-plugins qt6-svg-plugins
ARG RAY_VERSION
RUN test "$(dpkg-query -W -f='${Version}' ray-launcher)" = "$RAY_VERSION" \
    && apt-get install -y --no-install-recommends librsvg2-bin
COPY bundle /tmp/bundle
RUN bash /tmp/bundle
COPY runtime.LICENSE /AppDir/usr/share/doc/appimage-runtime/copyright
COPY io.github.hirusha_adi.ray.metainfo.xml /AppDir/usr/share/metainfo/io.github.hirusha_adi.ray.appdata.xml

FROM scratch
COPY --from=runtime /AppDir/ /
