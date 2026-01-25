#!/bin/bash
# PaperFlux - Verification Script

set -e

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

echo "========================================="
echo "  PaperFlux - System Verification"
echo "========================================="
echo ""

ERRORS=0
WARNINGS=0

# Check Ruby
echo -n "Checking Ruby... "
if command -v ruby &> /dev/null; then
    RUBY_VERSION=$(ruby -v | awk '{print $2}')
    echo -e "${GREEN}✓ Found Ruby $RUBY_VERSION${NC}"
else
    echo -e "${RED}✗ Ruby not found${NC}"
    ERRORS=$((ERRORS + 1))
fi

# Check Bundler
echo -n "Checking Bundler... "
if command -v bundle &> /dev/null; then
    BUNDLE_VERSION=$(bundle -v | awk '{print $3}')
    echo -e "${GREEN}✓ Found Bundler $BUNDLE_VERSION${NC}"
else
    echo -e "${RED}✗ Bundler not found${NC}"
    ERRORS=$((ERRORS + 1))
fi

# Check Docker
echo -n "Checking Docker... "
if command -v docker &> /dev/null; then
    DOCKER_VERSION=$(docker --version | awk '{print $3}' | tr -d ',')
    echo -e "${GREEN}✓ Found Docker $DOCKER_VERSION${NC}"
else
    echo -e "${YELLOW}⚠ Docker not found (optional for local development)${NC}"
    WARNINGS=$((WARNINGS + 1))
fi

# Check docker-compose
echo -n "Checking docker-compose... "
if command -v docker-compose &> /dev/null; then
    COMPOSE_VERSION=$(docker-compose --version | awk '{print $4}' | tr -d ',')
    echo -e "${GREEN}✓ Found docker-compose $COMPOSE_VERSION${NC}"
else
    echo -e "${YELLOW}⚠ docker-compose not found (optional for local development)${NC}"
    WARNINGS=$((WARNINGS + 1))
fi

# Check Chromium
echo -n "Checking Chromium/Chrome... "
if command -v chromium &> /dev/null; then
    echo -e "${GREEN}✓ Found Chromium${NC}"
elif command -v google-chrome &> /dev/null; then
    echo -e "${GREEN}✓ Found Google Chrome${NC}"
elif command -v chromium-browser &> /dev/null; then
    echo -e "${GREEN}✓ Found Chromium Browser${NC}"
else
    echo -e "${YELLOW}⚠ Chrome/Chromium not found (required for ticket generation)${NC}"
    WARNINGS=$((WARNINGS + 1))
fi

# Check ImageMagick
echo -n "Checking ImageMagick... "
if command -v convert &> /dev/null; then
    MAGICK_VERSION=$(convert -version | head -1 | awk '{print $3}')
    echo -e "${GREEN}✓ Found ImageMagick $MAGICK_VERSION${NC}"
else
    echo -e "${YELLOW}⚠ ImageMagick not found (required for image processing)${NC}"
    WARNINGS=$((WARNINGS + 1))
fi

echo ""
echo "Checking project files..."

# Check required files
FILES=("Gemfile" "app.rb" "lib/github_client.rb" "lib/ticket_generator.rb" "templates/ticket.html.erb" "Dockerfile" "docker-compose.yml")
for file in "${FILES[@]}"; do
    echo -n "  $file... "
    if [ -f "$file" ]; then
        echo -e "${GREEN}✓${NC}"
    else
        echo -e "${RED}✗ Missing${NC}"
        ERRORS=$((ERRORS + 1))
    fi
done

# Check .env
echo -n "  .env... "
if [ -f .env ]; then
    if grep -q "GITHUB_TOKEN=your_github_token_here" .env; then
        echo -e "${YELLOW}⚠ Not configured (default token)${NC}"
        WARNINGS=$((WARNINGS + 1))
    else
        echo -e "${GREEN}✓${NC}"
    fi
else
    echo -e "${YELLOW}⚠ Not found (will be created from .env.example)${NC}"
    WARNINGS=$((WARNINGS + 1))
fi

echo ""
echo "Checking Ruby dependencies..."
if [ -f Gemfile.lock ]; then
    bundle check > /dev/null 2>&1
    if [ $? -eq 0 ]; then
        echo -e "${GREEN}✓ All gems installed${NC}"
    else
        echo -e "${YELLOW}⚠ Some gems missing - run: bundle install${NC}"
        WARNINGS=$((WARNINGS + 1))
    fi
else
    echo -e "${YELLOW}⚠ Gemfile.lock not found - run: bundle install${NC}"
    WARNINGS=$((WARNINGS + 1))
fi

echo ""
echo "========================================="
if [ $ERRORS -eq 0 ]; then
    echo -e "${GREEN}✓ Verification complete!${NC}"
    if [ $WARNINGS -gt 0 ]; then
        echo -e "${YELLOW}⚠ $WARNINGS warning(s) found${NC}"
    fi
    echo ""
    echo "You can now:"
    echo "  - Run locally: ./start.sh"
    echo "  - Deploy with Docker: ./deploy.sh up"
else
    echo -e "${RED}✗ $ERRORS error(s) found${NC}"
    if [ $WARNINGS -gt 0 ]; then
        echo -e "${YELLOW}⚠ $WARNINGS warning(s) found${NC}"
    fi
    echo ""
    echo "Please fix the errors before continuing"
    exit 1
fi
