# The toolchain image every Linux CI job runs in.
#
# It is built to be reproducible: the base image is pinned by digest, the packages
# come from a dated snapshot of the Arch Linux package archive, and vcpkg is pinned
# to one commit. CI tags the image with a hash of this file, so the toolchain only
# changes when this file does. To update the toolchain, change the pins below.
#
# Only pull requests from branches in the main repository can publish a new
# image. A pull request from a fork that changes this file fails in CI. To accept
# one, a maintainer reviews the change and opens a pull request for it from a
# branch in the main repository. That run publishes the image, and the checks on
# the fork's pull request can then be re-run.
FROM archlinux:base-devel@sha256:25f10772416c8021a1a6bbdc2598c76b71645cc405335b52c02d13bdf37059a3

# Snapshot of the Arch package repositories, as YYYY/MM/DD.
# libglvnd, libx11, libxext, libxkbcommon and wayland are the headers vcpkg needs to
# build SDL3 with X11 and Wayland support. vulkan-icd-loader, vulkan-swrast (Mesa's
# software GPU, "lavapipe") and vulkan-validation-layers let the GPU tests run on
# runners that have no graphics card. xorg-server-xvfb (a display that exists only
# in memory) and imagemagick (to take and inspect a screenshot of it) are for
# tools/render-smoke.sh.
ARG ARCH_SNAPSHOT=2026/12/04

RUN echo "Server=https://archive.archlinux.org/repos/${ARCH_SNAPSHOT}/\$repo/os/\$arch" > /etc/pacman.d/mirrorlist \
 && pacman -Syyuu --noconfirm --needed \
      clang \
      cmake \
      curl \
      git \
      git-lfs \
      imagemagick \
      libglvnd \
      libx11 \
      libxext \
      libxkbcommon \
      ninja \
      python-pip \
      tar \
      unzip \
      vulkan-icd-loader \
      vulkan-swrast \
      vulkan-validation-layers \
      wayland \
      xorg-server-xvfb \
      zip \
 && pacman -Scc --noconfirm

# CMake formatter; not packaged by Arch.
RUN pip install --no-cache-dir --break-system-packages gersemi==0.29.2

# Keep this commit equal to "builtin-baseline" in vcpkg.json.
ARG VCPKG_COMMIT=bf19794383e8fb95eba5aa553235bc8ec2271688

RUN git init -q /opt/vcpkg \
 && git -C /opt/vcpkg fetch -q --depth 1 https://github.com/microsoft/vcpkg "${VCPKG_COMMIT}" \
 && git -C /opt/vcpkg checkout -q FETCH_HEAD \
 && /opt/vcpkg/bootstrap-vcpkg.sh -disableMetrics \
 && mkdir -p /var/cache/vcpkg-archives

ENV VCPKG_ROOT=/opt/vcpkg \
    VCPKG_DISABLE_METRICS=1 \
    VCPKG_DEFAULT_BINARY_CACHE=/var/cache/vcpkg-archives
