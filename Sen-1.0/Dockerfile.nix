# syntax=docker/dockerfile:1
FROM docker.io/nixos/nix:2.36.0

LABEL maintainer="Zalos Developers"
LABEL description="Nix (nixos-unstable) build environment for Zalos: builds the Nix package"

ENV NIX_CONFIG="experimental-features = nix-command flakes"

WORKDIR /workspace

CMD ["/bin/bash"]
