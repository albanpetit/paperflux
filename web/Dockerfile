# Production Dockerfile for PaperFlux GitHub Stats Generator
# Multi-stage build for smaller images
# Supports: amd64, arm64 (Docker Compose, Kamal, standalone)

FROM ruby:3.3-slim AS builder

# Install build dependencies
RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    git \
    && rm -rf /var/lib/apt/lists/* \
    && apt-get clean

WORKDIR /app

# Install gems (build stage)
COPY Gemfile Gemfile.lock* ./
RUN bundle config set --local deployment 'true' \
    && bundle config set --local without 'development test' \
    && bundle install --jobs 4 --retry 3

# Final stage
FROM ruby:3.3-slim

# Install runtime dependencies only
RUN apt-get update && apt-get install -y --no-install-recommends \
    # Chrome/Chromium and dependencies
    chromium \
    chromium-driver \
    fonts-liberation \
    fonts-noto-core \
    fonts-dejavu-core \
    # ImageMagick
    imagemagick \
    libmagickwand-dev \
    # Utilities
    curl \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && apt-get clean

# Configure ImageMagick to allow PDF processing and increase resource limits
RUN if [ -f /etc/ImageMagick-6/policy.xml ]; then \
      sed -i 's/rights="none" pattern="PDF"/rights="read|write" pattern="PDF"/' /etc/ImageMagick-6/policy.xml && \
      sed -i 's/<policy domain="resource" name="memory" value=".*"\/>/<policy domain="resource" name="memory" value="1GiB"\/>/' /etc/ImageMagick-6/policy.xml && \
      sed -i 's/<policy domain="resource" name="disk" value=".*"\/>/<policy domain="resource" name="disk" value="4GiB"\/>/' /etc/ImageMagick-6/policy.xml; \
    fi

# Set environment variables for Chrome
ENV CHROME_PATH=/usr/bin/chromium \
    PUPPETEER_EXECUTABLE_PATH=/usr/bin/chromium \
    CHROME_BIN=/usr/bin/chromium

WORKDIR /app

# Copy gems from builder
COPY --from=builder /usr/local/bundle /usr/local/bundle

# Copy application code
COPY . .

# Create necessary directories
RUN mkdir -p /app/tmp /app/log

# Set production environment
ENV RACK_ENV=production \
    PORT=4568

# Expose application port
EXPOSE 4568

# Health check
HEALTHCHECK --interval=30s --timeout=10s --start-period=40s --retries=3 \
    CMD curl -f http://localhost:4568/health || exit 1

# Run as non-root user for security
RUN useradd -m -u 1000 appuser && \
    chown -R appuser:appuser /app
USER appuser

# Start the application with Puma
CMD ["bundle", "exec", "puma", "-p", "4568", "-e", "production"]
