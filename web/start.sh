#!/bin/bash
# PaperFlux - Startup Script

set -e

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

echo "========================================="
echo "  PaperFlux GitHub Stats Generator"
echo "========================================="
echo ""

# Check if .env exists
if [ ! -f .env ]; then
    echo -e "${YELLOW}Warning: .env file not found${NC}"
    echo "Creating .env from .env.example..."
    cp .env.example .env
    echo -e "${RED}Please edit .env and add your GITHUB_TOKEN${NC}"
    exit 1
fi

# Check if GITHUB_TOKEN is set
if ! grep -q "GITHUB_TOKEN=ghp_" .env && ! grep -q "GITHUB_TOKEN=github_pat_" .env; then
    echo -e "${RED}Error: GITHUB_TOKEN not configured in .env${NC}"
    echo "Please edit .env and add your GitHub Personal Access Token"
    echo "Get one at: https://github.com/settings/tokens"
    exit 1
fi

# Check if bundle is installed
if ! command -v bundle &> /dev/null; then
    echo -e "${RED}Error: bundler not found${NC}"
    echo "Install it with: gem install bundler"
    exit 1
fi

# Install dependencies
echo -e "${GREEN}Installing dependencies...${NC}"
bundle install --quiet

# Get port from .env or use default
PORT=$(grep -E "^PORT=" .env | cut -d '=' -f2 || echo "4568")
PORT=${PORT:-4568}

# Get environment
RACK_ENV=$(grep -E "^RACK_ENV=" .env | cut -d '=' -f2 || echo "production")
RACK_ENV=${RACK_ENV:-production}

echo ""
echo -e "${GREEN}Starting PaperFlux...${NC}"
echo "Environment: $RACK_ENV"
echo "Port: $PORT"
echo ""
echo "Endpoints available at:"
echo "  - http://localhost:$PORT/health"
echo "  - http://localhost:$PORT/ticket/USERNAME"
echo "  - http://localhost:$PORT/preview/USERNAME"
echo ""
echo "Press Ctrl+C to stop"
echo ""

# Start the server
if [ "$RACK_ENV" = "production" ]; then
    bundle exec puma -C config/puma.rb
else
    bundle exec puma -p $PORT -e $RACK_ENV
fi
