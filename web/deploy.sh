#!/bin/bash
# PaperFlux - Docker Deployment Script

set -e

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

echo "========================================="
echo "  PaperFlux Docker Deployment"
echo "========================================="
echo ""

# Check if Docker is installed
if ! command -v docker &> /dev/null; then
    echo -e "${RED}Error: Docker not found${NC}"
    echo "Please install Docker first: https://docs.docker.com/get-docker/"
    exit 1
fi

# Check if docker-compose is installed
if ! command -v docker-compose &> /dev/null; then
    echo -e "${RED}Error: docker-compose not found${NC}"
    echo "Please install docker-compose: https://docs.docker.com/compose/install/"
    exit 1
fi

# Check if .env exists
if [ ! -f .env ]; then
    echo -e "${YELLOW}Warning: .env file not found${NC}"
    echo "Creating .env from .env.example..."
    cp .env.example .env
    echo -e "${RED}Please edit .env and add your GITHUB_TOKEN before deploying${NC}"
    exit 1
fi

# Check if GITHUB_TOKEN is set
if ! grep -q "GITHUB_TOKEN=ghp_" .env && ! grep -q "GITHUB_TOKEN=github_pat_" .env; then
    echo -e "${RED}Error: GITHUB_TOKEN not configured in .env${NC}"
    echo "Please edit .env and add your GitHub Personal Access Token"
    exit 1
fi

# Parse command
ACTION=${1:-up}

case $ACTION in
    up|start)
        echo -e "${GREEN}Starting PaperFlux with Docker Compose...${NC}"
        docker-compose up -d --build
        echo ""
        echo -e "${GREEN}PaperFlux is starting!${NC}"
        echo ""
        echo "Waiting for service to be ready..."
        sleep 10
        
        # Health check
        if curl -sf http://localhost:4568/health > /dev/null 2>&1; then
            echo -e "${GREEN}✓ Service is ready!${NC}"
            echo ""
            echo "Available at:"
            echo "  - http://localhost:4568/"
            echo "  - http://localhost:4568/health"
            echo "  - http://localhost:4568/ticket/USERNAME"
            echo ""
            echo "View logs: docker-compose logs -f"
            echo "Stop: ./deploy.sh stop"
        else
            echo -e "${YELLOW}Service is starting... check logs with: docker-compose logs -f${NC}"
        fi
        ;;
    
    stop|down)
        echo -e "${YELLOW}Stopping PaperFlux...${NC}"
        docker-compose down
        echo -e "${GREEN}✓ Stopped${NC}"
        ;;
    
    restart)
        echo -e "${YELLOW}Restarting PaperFlux...${NC}"
        docker-compose restart
        echo -e "${GREEN}✓ Restarted${NC}"
        ;;
    
    logs)
        docker-compose logs -f
        ;;
    
    build)
        echo -e "${BLUE}Building Docker image...${NC}"
        docker-compose build --no-cache
        echo -e "${GREEN}✓ Build complete${NC}"
        ;;
    
    status)
        echo -e "${BLUE}Service Status:${NC}"
        docker-compose ps
        echo ""
        if curl -sf http://localhost:4568/health > /dev/null 2>&1; then
            echo -e "${GREEN}✓ Service is healthy${NC}"
        else
            echo -e "${RED}✗ Service is not responding${NC}"
        fi
        ;;
    
    clean)
        echo -e "${YELLOW}Cleaning up Docker resources...${NC}"
        docker-compose down -v --remove-orphans
        docker system prune -f
        echo -e "${GREEN}✓ Cleanup complete${NC}"
        ;;
    
    *)
        echo "Usage: $0 {up|stop|restart|logs|build|status|clean}"
        echo ""
        echo "Commands:"
        echo "  up/start  - Start the service"
        echo "  stop/down - Stop the service"
        echo "  restart   - Restart the service"
        echo "  logs      - Show logs (Ctrl+C to exit)"
        echo "  build     - Rebuild Docker image"
        echo "  status    - Show service status"
        echo "  clean     - Clean up Docker resources"
        exit 1
        ;;
esac
