# PaperFlux - Deployment Guide

## Files Overview

### Configuration Files
- ✅ **Dockerfile** - Production-ready Docker image
- ✅ **docker-compose.yml** - Docker Compose configuration
- ✅ **.dockerignore** - Files to exclude from Docker build
- ✅ **.env.example** - Environment variables template
- ✅ **.gitignore** - Git ignore rules
- ✅ **config/puma.rb** - Puma server configuration

### Scripts
- ✅ **start.sh** - Start application locally
- ✅ **deploy.sh** - Docker deployment management
- ✅ **verify.sh** - System requirements verification
- ✅ **Makefile** - Common tasks shortcuts

### Documentation
- ✅ **README.md** - Complete documentation
- ✅ **DEPLOYMENT.md** - This file

## Quick Start

### 1. Local Development

```bash
# Verify system
./verify.sh

# Install dependencies
make install

# Start application
make start
# OR
./start.sh
```

### 2. Docker Deployment

```bash
# Verify Docker is installed
docker --version
docker-compose --version

# Configure environment
cp .env.example .env
# Edit .env and add your GITHUB_TOKEN

# Deploy
make deploy
# OR
./deploy.sh up

# Check status
make docker-status

# View logs
make docker-logs
```

## Production Checklist

### Before Deployment

- [ ] Copy `.env.example` to `.env`
- [ ] Configure `GITHUB_TOKEN` in `.env`
- [ ] Generate secure `SESSION_SECRET` (use: `openssl rand -hex 64`)
- [ ] Set `RACK_ENV=production` in `.env`
- [ ] Review resource limits in `docker-compose.yml`
- [ ] Set up reverse proxy (nginx/Caddy) with HTTPS
- [ ] Configure firewall rules
- [ ] Set up monitoring/alerting
- [ ] Configure log rotation
- [ ] Set up backup strategy

### Security Hardening

1. **Environment Variables**
   ```bash
   # Never commit .env to git
   # Use strong, unique SESSION_SECRET
   openssl rand -hex 64
   ```

2. **Reverse Proxy (nginx example)**
   ```nginx
   server {
       listen 443 ssl http2;
       server_name paperflux.example.com;
       
       ssl_certificate /path/to/cert.pem;
       ssl_certificate_key /path/to/key.pem;
       
       location / {
           proxy_pass http://localhost:4568;
           proxy_set_header Host $host;
           proxy_set_header X-Real-IP $remote_addr;
           proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
           proxy_set_header X-Forwarded-Proto $scheme;
           
           # Rate limiting
           limit_req zone=api burst=10 nodelay;
       }
   }
   ```

3. **Firewall**
   ```bash
   # Allow only necessary ports
   ufw allow 80/tcp
   ufw allow 443/tcp
   ufw enable
   ```

### Monitoring

1. **Health Check**
   ```bash
   # Manual check
   curl http://localhost:4568/health
   
   # Automated monitoring (add to cron)
   */5 * * * * curl -sf http://localhost:4568/health || systemctl restart paperflux
   ```

2. **Docker Health Check**
   ```bash
   # Check container health
   docker inspect --format='{{.State.Health.Status}}' paperflux
   ```

3. **Logs**
   ```bash
   # View logs
   docker-compose logs -f
   
   # Or with make
   make docker-logs
   ```

### Performance Tuning

1. **Puma Workers**
   Edit `config/puma.rb`:
   ```ruby
   workers ENV.fetch("WEB_CONCURRENCY") { 4 }  # Adjust based on CPU cores
   ```

2. **Memory Limits**
   Edit `docker-compose.yml`:
   ```yaml
   deploy:
     resources:
       limits:
         memory: 4G  # Adjust based on available RAM
   ```

3. **Chrome/Chromium**
   - Ensure `shm_size: '512mb'` is set
   - Monitor memory usage with `docker stats`

### Backup Strategy

1. **Configuration Backup**
   ```bash
   # Backup .env and configs
   tar -czf paperflux-config-$(date +%Y%m%d).tar.gz .env config/
   ```

2. **Docker Image Backup**
   ```bash
   # Save Docker image
   docker save paperflux:latest | gzip > paperflux-image-$(date +%Y%m%d).tar.gz
   ```

## Troubleshooting

### Application Won't Start

1. Check logs:
   ```bash
   docker-compose logs
   ```

2. Verify .env configuration:
   ```bash
   cat .env | grep GITHUB_TOKEN
   ```

3. Check system resources:
   ```bash
   docker stats
   free -h
   ```

### Chrome/Chromium Errors

1. Ensure shared memory is configured:
   ```yaml
   shm_size: '512mb'
   ```

2. Check security options:
   ```yaml
   security_opt:
     - seccomp:unconfined
   ```

### High Memory Usage

1. Reduce Puma workers in `config/puma.rb`
2. Increase Docker memory limits
3. Monitor with: `docker stats paperflux`

### GitHub API Rate Limits

- Authenticated: 5,000 requests/hour
- Use caching if needed
- Monitor rate limit headers in responses

## Maintenance

### Update Dependencies

```bash
# Update gems
bundle update

# Rebuild Docker image
make docker-build
```

### Clean Up

```bash
# Clean local files
make clean

# Clean Docker resources
./deploy.sh clean
```

### Restart Service

```bash
# Local
make restart

# Docker
make docker-restart
```

## Support

For issues:
1. Check logs: `make docker-logs`
2. Verify configuration: `./verify.sh`
3. Review health: `curl http://localhost:4568/health`
4. Check GitHub issues

## Production Deployment Examples

### Systemd Service (without Docker)

Create `/etc/systemd/system/paperflux.service`:

```ini
[Unit]
Description=PaperFlux GitHub Stats Generator
After=network.target

[Service]
Type=simple
User=paperflux
WorkingDirectory=/opt/paperflux
Environment="RACK_ENV=production"
EnvironmentFile=/opt/paperflux/.env
ExecStart=/usr/local/bin/bundle exec puma -C config/puma.rb
Restart=always
RestartSec=10

[Install]
WantedBy=multi-user.target
```

Enable and start:
```bash
sudo systemctl enable paperflux
sudo systemctl start paperflux
sudo systemctl status paperflux
```

### Docker Swarm

```bash
# Initialize swarm
docker swarm init

# Deploy stack
docker stack deploy -c docker-compose.yml paperflux

# Check services
docker service ls
```

### Kubernetes

See `k8s/` directory for Kubernetes manifests (TODO).

## License

MIT
