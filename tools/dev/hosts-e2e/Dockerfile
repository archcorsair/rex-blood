# The dev image with the login shells people really use. Built by tools/dev/hosts-e2e/run.
ARG ARCH=arm64
FROM rexblood-dev:${ARCH}
RUN apt-get update && apt-get install -y --no-install-recommends fish tcsh zsh iproute2 && rm -rf /var/lib/apt/lists/*
