# PaperFlux - GitHub Stats Thermal Printer Ticket Generator

A web service that generates thermal printer-style tickets displaying GitHub user statistics. Perfect for creating physical printouts of your GitHub activity on thermal receipt printers (384px width).

## Features

- **GitHub Statistics**: Displays user profile, repositories, commits, stars, forks, and more
- **7-Day Activity**: Shows commit activity and contributions over the last week
- **GraphQL Integration**: Uses GitHub's GraphQL API for accurate contribution metrics
- **Thermal Printer Format**: Generates 384px wide black & white images optimized for thermal printers
- **Docker Support**: Easy deployment with Docker and Docker Compose
- **RESTful API**: Simple HTTP endpoints for generating tickets

## Prerequisites

- Docker and Docker Compose (recommended)
- OR Ruby 3.2+ with Chromium/Chrome browser
- GitHub Personal Access Token

## Quick Start with Docker

1. **Clone the repository**
   ```bash
   git clone <repository-url>
   cd web
   ```

2. **Configure environment variables**
   ```bash
   cp .env.example .env
   ```

3. **Edit `.env` and add your GitHub token**
   ```bash
   GITHUB_TOKEN=your_github_token_here
   ```

   Get a GitHub token at: https://github.com/settings/tokens
   Required scopes: `public_repo`, `read:user`

4. **Build and run with Docker Compose**
   ```bash
   docker-compose up -d
   ```

5. **Access the service**
   ```bash
   # Health check
   curl http://localhost:4568/health

   # Generate a ticket for a GitHub user
   curl http://localhost:4568/ticket/torvalds > ticket.png

   # Preview HTML in browser
   open http://localhost:4568/preview/torvalds
   ```

## API Endpoints

### `GET /`
Returns service information and available endpoints.

**Response:**
```json
{
  "service": "PaperFlux",
  "description": "GitHub stats thermal printer ticket generator",
  "endpoints": {
    "/ticket/:username": "Generate a ticket image for a GitHub user",
    "/ticket/:username.png": "Same as above (explicit PNG format)",
    "/preview/:username": "Preview the HTML template (for debugging)",
    "/health": "Health check endpoint"
  }
}
```

### `GET /health`
Health check endpoint for monitoring.

**Response:**
```json
{"status": "ok"}
```

### `GET /ticket/:username`
Generate a thermal printer ticket PNG image for a GitHub user.

**Parameters:**
- `username` (path): GitHub username

**Response:**
- Content-Type: `image/png`
- Cache-Control: `public, max-age=300`

**Example:**
```bash
curl http://localhost:4568/ticket/torvalds > torvalds.png
```

### `GET /ticket/:username.png`
Same as `/ticket/:username`

### `GET /preview/:username`
Preview the HTML template in browser (useful for debugging).

**Parameters:**
- `username` (path): GitHub username

**Response:**
- Content-Type: `text/html`

**Example:**
```
http://localhost:4568/preview/torvalds
```

### `GET /debug/:username`
Debug endpoint showing raw GitHub API data and computed statistics.

**Response:**
```json
{
  "total_events": 300,
  "push_events_count": 45,
  "week_push_events_count": 12,
  "total_commits_in_week": 28,
  ...
}
```

## Manual Installation (Without Docker)

### System Dependencies

**Ubuntu/Debian:**
```bash
sudo apt-get update
sudo apt-get install -y chromium chromium-driver imagemagick libmagickwand-dev
```

**macOS:**
```bash
brew install chromium imagemagick
```

### Ruby Dependencies

```bash
bundle install
```

### Configuration

1. Copy `.env.example` to `.env`
2. Add your GitHub token to `.env`

### Running

```bash
# Development
bundle exec ruby app.rb

# Production with Puma
bundle exec puma -C config/puma.rb
```

## Docker Configuration

### Building the Image

```bash
docker build -t paperflux:latest .
```

### Running the Container

```bash
docker run -d \
  --name paperflux \
  -p 4568:4568 \
  -e GITHUB_TOKEN=your_token_here \
  --shm-size=512m \
  --security-opt seccomp:unconfined \
  paperflux:latest
```

### Docker Compose

The included `docker-compose.yml` provides:
- Automatic container restart
- Health checks
- Resource limits (2 CPU, 2GB RAM)
- Logging configuration
- Proper Chrome/Chromium configuration

```bash
# Start
docker-compose up -d

# View logs
docker-compose logs -f

# Stop
docker-compose down

# Rebuild
docker-compose up -d --build
```

## Environment Variables

| Variable | Required | Default | Description |
|----------|----------|---------|-------------|
| `GITHUB_TOKEN` | Yes | - | GitHub Personal Access Token |
| `PORT` | No | 4568 | Server port |
| `RACK_ENV` | No | production | Environment (development/production) |
| `SESSION_SECRET` | No | (random) | Session secret key |
| `CHROME_PATH` | No | auto | Path to Chrome/Chromium binary |

## Ticket Format

The generated tickets are:
- **Width**: 384 pixels (standard thermal printer width)
- **Format**: PNG
- **Color**: Black & white (1-bit)
- **Sections**:
  - Header with GitHub logo
  - User bio (if available)
  - Main commit count with progress bar
  - Followers, repos, and forks stats
  - 7-day commit activity chart
  - Weekly contribution summary
  - Top programming languages
  - Top 3 repositories (with stars, forks, size, age)
  - Footer with username and timestamp

## Printing

To print on a thermal printer:

1. Generate the ticket PNG
2. Use your thermal printer's software or command-line tools
3. For ESC/POS printers, use tools like `escpos-printer` or similar

Example with CUPS:
```bash
lp -d thermal_printer ticket.png
```

## Production Deployment

### Security Considerations

1. **Environment Variables**: Never commit `.env` to version control
2. **HTTPS**: Use a reverse proxy (nginx, Caddy) with SSL/TLS
3. **Rate Limiting**: Implement rate limiting to prevent API abuse
4. **Firewall**: Restrict access to the application port
5. **Updates**: Keep dependencies and base images updated

### Reverse Proxy Example (nginx)

```nginx
server {
    listen 80;
    server_name paperflux.example.com;

    location / {
        proxy_pass http://localhost:4568;
        proxy_set_header Host $host;
        proxy_set_header X-Real-IP $remote_addr;
        proxy_set_header X-Forwarded-For $proxy_add_x_forwarded_for;
        proxy_set_header X-Forwarded-Proto $scheme;
    }
}
```

### Monitoring

Health check endpoint for monitoring tools:
```bash
curl http://localhost:4568/health
```

Docker health check is built-in and runs every 30 seconds.

## Troubleshooting

### Chrome/Chromium Issues

If you see Chrome-related errors:
- Ensure `--shm-size=512m` is set (required for headless Chrome)
- Check `--security-opt seccomp:unconfined` is enabled
- Verify Chrome binary path with `which chromium`

### GitHub API Rate Limits

- Authenticated requests: 5,000 per hour
- Unauthenticated: 60 per hour
- GraphQL: 5,000 points per hour

Use a GitHub token to increase rate limits.

### Memory Issues

Increase Docker container memory:
```yaml
deploy:
  resources:
    limits:
      memory: 4G
```

## Development

### Running Tests

```bash
bundle exec ruby test_evolution.rb
```

### Debugging

Use the `/preview/:username` endpoint to see the HTML template in browser.

Use the `/debug/:username` endpoint to see raw GitHub API data.

### Code Structure

```
.
├── app.rb                   # Main Sinatra application
├── lib/
│   ├── github_client.rb     # GitHub API client (REST + GraphQL)
│   └── ticket_generator.rb  # HTML to PNG converter
├── templates/
│   └── ticket.html.erb      # Ticket HTML template
├── public/
│   └── images/
│       └── github-logo.png  # GitHub logo
├── config/
│   └── puma.rb             # Puma server configuration
├── Dockerfile              # Production Docker image
├── docker-compose.yml      # Docker Compose configuration
└── .env.example           # Environment variables template
```

## License

MIT

## Credits

Built with:
- [Sinatra](http://sinatrarb.com/) - Web framework
- [Ferrum](https://github.com/rubycdp/ferrum) - Headless Chrome driver
- [MiniMagick](https://github.com/minimagick/minimagick) - Image processing
- [Faraday](https://lostisland.github.io/faraday/) - HTTP client
- [GitHub API](https://docs.github.com/en/rest) - User and repository data

## Support

For issues and feature requests, please open an issue on GitHub.
