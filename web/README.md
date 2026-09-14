# PaperFlux — Web Service

Renders a GitHub user's statistics as a thermal-printer ticket: a PNG 384 px wide,
pure black and white, ready to be printed by the [PaperFlux board](../fw/).

In production, it runs at `https://paperflux.albanpetit.com`.

---

## The ticket

From top to bottom:

1. Header: GitHub logo, "Profile Stats", date
2. User bio, truncated to 100 characters
3. **Total stars** across all public repositories, with a progress bar towards a goal
   of 1.5× the current count (at least 100)
4. Followers, public repositories, total forks
5. **Commits (7 days)**: bar chart of daily contributions, today included
6. **Activity (7 days)**: commits, pushes, pull requests, issues, reviews
7. **Top languages**: the 5 most frequent primary languages among the repositories
8. **Top repositories**: the 3 most starred, with stars, forks, size and age
9. Footer: `@username`, profile URL, generation time

---

## How it works

```text
GET /ticket/:username
  │
  ├─ GithubClient      REST:    user, repositories (all pages), public events (up to 300)
  │  lib/github_client.rb  GraphQL: contributionsCollection for the last 7 days
  │
  ├─ ERB template      templates/ticket.html.erb
  │
  ├─ TicketGenerator   headless Chromium (Ferrum), 384 px viewport, full-page screenshot
  │  lib/ticket_generator.rb
  │
  └─ MiniMagick        resize to 384 px, grayscale, 50 % threshold, 1-bit PNG
```

- **Commit figures** come from GraphQL, because public events do not reliably
  report how many commits a push carries. If the GraphQL query fails, the
  service counts public events instead.
- **The Chromium instance** is started on the first request and reused for later
  ones. It is shut down with the process.
- **The 7-day window** is based on the server's local date. In the container,
  that date is UTC.

### Contract with the firmware

The firmware accepts a **1-bit, grayscale or paletted, non-interlaced PNG of at most
32 KB** and crops anything wider than 384 px. This service produces exactly that.
A typical ticket is about 8 KB. Any change to the image pipeline must keep
producing this format.

---

## API

| Endpoint | Response |
|---|---|
| `GET /` | JSON: service name and endpoint list |
| `GET /health` | JSON `{"status":"ok"}`. Used by Docker and Kamal health checks |
| `GET /ticket/:username` | `image/png`, the ticket. `Cache-Control: public, max-age=300` |
| `GET /ticket/:username.png` | Same as above |
| `GET /preview/:username` | `text/html`, the ticket template before rasterisation |
| `GET /debug/:username` | JSON, raw event counts and computed weekly figures |

Errors are JSON:

| Status | Cause |
|---|---|
| `400` | Username does not match `^[a-zA-Z0-9_-]{1,39}$` |
| `404` | Unknown GitHub user, or unknown route |
| `500` | Rendering failed. The backtrace is in the server log |

```bash
curl http://localhost:4568/ticket/torvalds > ticket.png
open http://localhost:4568/preview/torvalds
```

---

## Configuration

Environment variables, read from `.env` (copy [.env.example](.env.example)):

| Variable | Required | Default | Purpose |
|---|---|---|---|
| `GITHUB_TOKEN` | yes | — | GitHub token (scopes `public_repo`, `read:user`). GraphQL rejects unauthenticated calls, and REST allows only 60 requests/hour without it |
| `SESSION_SECRET` | yes | — | Rack session secret. The app **refuses to start** (`KeyError`) without it. Generate with `openssl rand -hex 64` |
| `PORT` | no | `4568` | Listening port |
| `RACK_ENV` | no | `production` | `development` shows exceptions in responses |
| `WEB_CONCURRENCY` | no | `2` | Puma workers, read by [config/puma.rb](config/puma.rb) |
| `PUMA_THREADS` | no | `5` | Threads per worker, read by [config/puma.rb](config/puma.rb) |
| `CHROME_PATH` | no | auto | Chromium binary. Set to `/usr/bin/chromium` in the image |

> [!NOTE]
> `app.rb` loads `.env` with `Dotenv.overload`, so **values in `.env` take
> precedence over variables already set in the environment**.

`config/puma.rb` is loaded by `start.sh` in production and by Kamal. The Docker
image's default command starts Puma without it, in single mode.

---

## Running locally

### With Docker Compose

```bash
cp .env.example .env    # fill in GITHUB_TOKEN and SESSION_SECRET
docker compose up -d
docker compose logs -f
```

[docker-compose.yml](docker-compose.yml) already sets what headless Chromium
needs in a container: `shm_size: 512mb` and `seccomp:unconfined`. It also sets a
2 CPU / 2 GB limit and a health check.

### Without Docker

Requirements: Ruby 3.3, Bundler, Chromium or Chrome, ImageMagick.

```bash
# macOS
brew install chromium imagemagick
# Debian / Ubuntu
sudo apt-get install -y chromium imagemagick libmagickwand-dev

bundle install
bundle exec puma -p 4568 -e development
```

`./start.sh` does the same after checking `.env`. Note that it only accepts
tokens starting with `ghp_` or `github_pat_`. `./verify.sh` lists the missing
system dependencies.

### Dev container

[.devcontainer/](.devcontainer/) builds the production image with the repository
mounted, and forwards port 4568. It passes `GITHUB_TOKEN` through from the host.

### Make targets

| Target | Action |
|---|---|
| `make install` | `bundle install` |
| `make start` / `stop` / `restart` | Local Puma via `start.sh` |
| `make test` | Calls `/health` on localhost |
| `make docker-up` / `docker-down` / `docker-logs` / `docker-status` | Docker Compose via `deploy.sh` |
| `make kamal-deploy` / `kamal-logs` / `kamal-status` / `kamal-rollback` | Kamal via `kamal-deploy.sh` |

---

## Deployment

Production is deployed with [Kamal 2](https://kamal-deploy.org), configured in
[config/deploy.yml](config/deploy.yml):

- **Image.** Built for `arm64` and pushed to `ghcr.io/albanpetit/paperflux`.
- **Host.** A single one, reached over SSH through Cloudflare Access (`cloudflared`).
- **Routing.** kamal-proxy routes `APP_HOST` to port 4568 and health-checks
  `/health`. TLS is terminated by Cloudflare, so the proxy runs without SSL.
- **Storage.** Logs and temporary files go to `/srv/apps/paperflux/{log,tmp}`
  on the host.

### From GitHub Actions

| Workflow | Trigger | Does |
|---|---|---|
| [setup.yml](../.github/workflows/setup.yml) | manual | `kamal setup`: first-time server provisioning |
| [deploy.yml](../.github/workflows/deploy.yml) | push to `main` touching `web/**`, or manual | `kamal proxy reboot` then `kamal deploy` |

Repository secrets they need:

| Secret | Used for |
|---|---|
| `DEPLOY_HOST`, `DEPLOY_USER` | SSH target |
| `APP_HOST` | Public hostname routed by kamal-proxy |
| `SSH_PRIVATE_KEY` | SSH key for `DEPLOY_USER` |
| `CF_ACCESS_CLIENT_ID`, `CF_ACCESS_CLIENT_SECRET` | Cloudflare Access service token |
| `GH_API_TOKEN` | Written as `GITHUB_TOKEN` to `.kamal/secrets`: the app's GitHub API token and the registry password |
| `SESSION_SECRET` | App session secret |

### From a workstation

```bash
cp .kamal/secrets-example .kamal/secrets     # gitignored
export DEPLOY_HOST=… DEPLOY_USER=… APP_HOST=…
kamal deploy
```

`cloudflared` must be installed and logged in. Useful aliases: `kamal logs`,
`kamal shell`, `kamal console`.

---

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| `KeyError: key not found: "SESSION_SECRET"` at boot | `SESSION_SECRET` missing from `.env` or the Kamal secrets |
| `500` on `/ticket`, Chromium errors in the log | Not enough shared memory or seccomp blocking Chromium. Keep `shm_size` and `seccomp:unconfined` |
| `[GithubClient] GraphQL errors` in the log | Missing or invalid token. Weekly figures fall back to public events, which undercount |
| `403` from GitHub, stats all zero | Rate limit reached (5 000 requests/hour with a token) |
| Ticket date looks off by a few hours | The container runs in UTC |

---

## Project layout

```text
web/
├── app.rb                    # Sinatra routes, validation, error handling
├── config.ru
├── lib/
│   ├── github_client.rb      # GitHub REST + GraphQL, statistics
│   └── ticket_generator.rb   # ERB → Chromium screenshot → 1-bit PNG
├── templates/ticket.html.erb # ticket layout (384 px)
├── public/images/            # GitHub logo
├── config/
│   ├── puma.rb
│   └── deploy.yml            # Kamal
├── .kamal/                   # deploy hooks, secrets template
├── .devcontainer/
├── Dockerfile
├── docker-compose.yml
├── Makefile
└── start.sh, deploy.sh, kamal-deploy.sh, verify.sh
```
