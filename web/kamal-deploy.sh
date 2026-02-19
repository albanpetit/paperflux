#!/bin/bash
# Kamal Deployment Script for PaperFlux

set -e

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

echo "========================================="
echo "  PaperFlux - Kamal Deployment"
echo "========================================="
echo ""

# Check if Kamal is installed
if ! command -v kamal &> /dev/null; then
    echo -e "${RED}Error: Kamal not found${NC}"
    echo "Install with: gem install kamal"
    exit 1
fi

# Check if .kamal/secrets exists
if [ ! -f .kamal/secrets ]; then
    echo -e "${YELLOW}Warning: .kamal/secrets not found${NC}"
    echo "Creating from example..."
    cp .kamal/secrets-example .kamal/secrets
    chmod +x .kamal/secrets
    echo -e "${RED}Please edit .kamal/secrets with your values before deploying${NC}"
    exit 1
fi

# Check if config/deploy.yml is configured
if grep -q "YOUR_SERVER_IP_OR_HOSTNAME" config/deploy.yml; then
    echo -e "${RED}Error: config/deploy.yml not configured${NC}"
    echo "Please edit config/deploy.yml and set:"
    echo "  - Your server IP or hostname"
    echo "  - Your SSH username"
    exit 1
fi

# Parse command
COMMAND=${1:-deploy}

case $COMMAND in
    setup)
        echo -e "${BLUE}Setting up Kamal on remote server...${NC}"
        echo "This will install Docker and set up the environment"
        kamal setup
        ;;
    
    deploy)
        echo -e "${GREEN}Deploying PaperFlux with Kamal...${NC}"
        kamal deploy
        echo ""
        echo -e "${GREEN}✓ Deployment complete!${NC}"
        echo ""
        echo "Check status: ./kamal-deploy.sh status"
        echo "View logs: ./kamal-deploy.sh logs"
        ;;
    
    redeploy)
        echo -e "${YELLOW}Redeploying PaperFlux...${NC}"
        kamal redeploy
        ;;
    
    rollback)
        echo -e "${YELLOW}Rolling back to previous version...${NC}"
        kamal rollback
        ;;
    
    restart)
        echo -e "${YELLOW}Restarting application...${NC}"
        kamal app restart
        ;;
    
    stop)
        echo -e "${YELLOW}Stopping application...${NC}"
        kamal app stop
        ;;
    
    start)
        echo -e "${GREEN}Starting application...${NC}"
        kamal app start
        ;;
    
    logs)
        echo -e "${BLUE}Showing application logs...${NC}"
        kamal app logs --follow
        ;;
    
    status)
        echo -e "${BLUE}Application status:${NC}"
        kamal app details
        ;;
    
    console)
        echo -e "${BLUE}Opening Rails console...${NC}"
        kamal app exec --interactive "bundle exec irb"
        ;;
    
    shell)
        echo -e "${BLUE}Opening shell...${NC}"
        kamal app exec --interactive "/bin/bash"
        ;;
    
    build)
        echo -e "${BLUE}Building Docker image...${NC}"
        kamal build deliver
        ;;
    
    env)
        echo -e "${BLUE}Managing environment variables...${NC}"
        kamal env ${@:2}
        ;;
    
    traefik)
        echo -e "${BLUE}Managing Traefik...${NC}"
        kamal traefik ${@:2}
        ;;
    
    version)
        echo -e "${BLUE}Current deployed version:${NC}"
        kamal app version
        ;;
    
    remove)
        echo -e "${RED}Removing application from server...${NC}"
        read -p "Are you sure? This will remove all containers. (y/N): " -n 1 -r
        echo
        if [[ $REPLY =~ ^[Yy]$ ]]; then
            kamal remove
            echo -e "${GREEN}✓ Removed${NC}"
        else
            echo "Cancelled"
        fi
        ;;
    
    help|*)
        echo "Usage: $0 {command}"
        echo ""
        echo "Commands:"
        echo "  setup       - Initial setup on remote server"
        echo "  deploy      - Deploy application"
        echo "  redeploy    - Redeploy without building new image"
        echo "  rollback    - Rollback to previous version"
        echo "  restart     - Restart application"
        echo "  stop        - Stop application"
        echo "  start       - Start application"
        echo "  logs        - View application logs"
        echo "  status      - Show application status"
        echo "  console     - Open IRB console"
        echo "  shell       - Open bash shell"
        echo "  build       - Build and deliver Docker image"
        echo "  env         - Manage environment variables"
        echo "  traefik     - Manage Traefik proxy"
        echo "  version     - Show deployed version"
        echo "  remove      - Remove application from server"
        echo "  help        - Show this help"
        ;;
esac
