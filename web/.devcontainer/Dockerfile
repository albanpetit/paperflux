FROM mcr.microsoft.com/devcontainers/ruby:3.3-bookworm

# Install dependencies for Chromium and ImageMagick
RUN apt-get update && apt-get install -y --no-install-recommends \
    chromium \
    chromium-driver \
    imagemagick \
    libmagickwand-dev \
    fonts-liberation \
    fonts-noto-core \
    fonts-dejavu-core \
    curl \
    && rm -rf /var/lib/apt/lists/* \
    && apt-get clean

# Set Chromium path for Ferrum
ENV CHROME_PATH=/usr/bin/chromium
ENV PUPPETEER_EXECUTABLE_PATH=/usr/bin/chromium

# Set working directory
WORKDIR /workspaces
