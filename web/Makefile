.PHONY: help install start stop restart logs build test verify clean deploy docker-up docker-down docker-logs docker-build kamal-setup kamal-deploy kamal-logs kamal-status kamal-restart kamal-rollback

help: ## Show this help message
	@echo "PaperFlux - GitHub Stats Thermal Printer Generator"
	@echo ""
	@echo "Available commands:"
	@grep -E '^[a-zA-Z_-]+:.*?## .*$$' $(MAKEFILE_LIST) | sort | awk 'BEGIN {FS = ":.*?## "}; {printf "  \033[36m%-15s\033[0m %s\n", $$1, $$2}'

install: ## Install dependencies
	bundle install

verify: ## Verify system requirements
	./verify.sh

start: ## Start the application locally
	./start.sh

stop: ## Stop the application
	pkill -f "puma" || true

restart: stop start ## Restart the application

logs: ## Show application logs
	tail -f log/*.log

test: ## Run a quick test
	@echo "Testing health endpoint..."
	@curl -sf http://localhost:4568/health && echo "✓ Service is running" || echo "✗ Service is not running"

clean: ## Clean temporary files
	rm -rf tmp/* log/*.log *.png

# Docker commands
docker-up: ## Start with Docker Compose
	./deploy.sh up

docker-down: ## Stop Docker containers
	./deploy.sh stop

docker-restart: ## Restart Docker containers
	./deploy.sh restart

docker-logs: ## Show Docker logs
	./deploy.sh logs

docker-build: ## Build Docker image
	./deploy.sh build

docker-status: ## Show Docker status
	./deploy.sh status

deploy: docker-up ## Deploy with Docker (alias for docker-up)

# Kamal commands (for Mac M1 server deployment)
kamal-setup: ## Setup Kamal on remote server
	./kamal-deploy.sh setup

kamal-deploy: ## Deploy with Kamal to Mac M1
	./kamal-deploy.sh deploy

kamal-logs: ## Show Kamal deployment logs
	./kamal-deploy.sh logs

kamal-status: ## Show Kamal deployment status
	./kamal-deploy.sh status

kamal-restart: ## Restart Kamal deployment
	./kamal-deploy.sh restart

kamal-rollback: ## Rollback Kamal deployment
	./kamal-deploy.sh rollback
