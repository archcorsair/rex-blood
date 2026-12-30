# Linux dev and test image: Blood 0.0.25, wgpu-native, KWin (virtual), lavapipe, sshd, input methods.
# Build with tools/dev/dev build. Works on arm64 and amd64.
FROM debian:13-slim
ARG BLOOD_VERSION=0.0.25
ARG WGPU_VERSION=v29.0.1.1
RUN apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates curl git unzip xz-utils file jq patchelf python3 pkg-config make procps \
    clang-19 lld-19 llvm-19 libc6-dev \
    libwayland-dev wayland-protocols libwayland-bin libxkbcommon-dev libxcb1-dev libxcb-randr0-dev \
    libfreetype-dev libharfbuzz-dev libfontconfig-dev libdbus-1-dev \
    mesa-vulkan-drivers vulkan-tools fonts-dejavu-core fonts-jetbrains-mono fonts-noto-core fonts-noto-extra fonts-noto-cjk fonts-noto-color-emoji \
    kwin-wayland kwin-style-breeze breeze-cursor-theme plasma-wayland-protocols libcap2-bin openbox xvfb dbus dbus-x11 xwayland wl-clipboard wtype grim imagemagick \
    openssh-client openssh-server rpm \
  && (setcap -r /usr/bin/kwin_wayland || true) \
  && rm -rf /var/lib/apt/lists/*
RUN for t in clang clang++ ld.lld llvm-ar llvm-profdata; do ln -sf /usr/bin/$t-19 /usr/local/bin/$t; done
RUN set -eu; \
    case "$(uname -m)" in \
      aarch64) W=aarch64; WS=015fcdf1dbae82e614a783cc38017e5399ae0927a889fe9b69c9b664bc61b47a; B=linux-arm64; BS=68a0dd09f4386ee8a39c4120857e015fc94afa1830ca98341bb7a0fb294b2249;; \
      x86_64) W=x86_64; WS=95a4d90c071005a98d03eab348beaa6b07e16eb00d1dcdb9f8348f75eb97ec5a; B=linux-x86_64; BS=0c5e90877eda2a174500dbe02f37b35b0c5e771a7e60919b3eb42cb517fd7e84;; \
    esac; \
    mkdir -p /tmp/w && cd /tmp/w; \
    curl -fsSL -o w.zip "https://github.com/gfx-rs/wgpu-native/releases/download/${WGPU_VERSION}/wgpu-linux-$W-release.zip"; \
    echo "$WS  w.zip" | sha256sum -c -; unzip -q w.zip -d w; \
    mkdir -p /usr/local/include/webgpu /usr/local/lib; \
    find w -name '*.h' -exec cp {} /usr/local/include/webgpu/ \; ; find w -name 'libwgpu_native.so' -exec cp {} /usr/local/lib/ \; ; \
    curl -fsSL -o b.tgz "https://github.com/anomalyco/blood/releases/download/v${BLOOD_VERSION}/blood-${BLOOD_VERSION}-$B.tar.gz"; \
    echo "$BS  b.tgz" | sha256sum -c -; \
    curl -fsSL -o SHA256SUMS.txt "https://github.com/anomalyco/blood/releases/download/v${BLOOD_VERSION}/SHA256SUMS.txt"; \
    curl -fsSL -o install.sh "https://raw.githubusercontent.com/anomalyco/blood/v${BLOOD_VERSION}/tools/install/install.sh"; \
    cp b.tgz "blood-${BLOOD_VERSION}-$B.tar.gz"; \
    sh install.sh --version "${BLOOD_VERSION}" --archive "blood-${BLOOD_VERSION}-$B.tar.gz" --checksums SHA256SUMS.txt; \
    ldconfig; cd /; rm -rf /tmp/w
ENV PATH=/root/.blood/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    BLOOD_CC=clang BLOOD_CPU=generic LANG=C.UTF-8
WORKDIR /src
