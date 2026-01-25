# PaperFlux

A web service that generates thermal printer-style tickets displaying GitHub user statistics. Perfect for creating physical printouts of your GitHub activity on thermal receipt printers (384px width).

PaperFlux is an integrated hardware/software project combining a web application, embedded firmware, and custom electronic circuit design.

## Project Structure

```
paperflux/
├── web/          # Web application (Ruby/Sinatra)
├── fw/           # Embedded firmware (C++ with PlatformIO)
├── ecad/         # Electronic design (KiCAD)
├── mcad/         # Mechanical design (3D models)
├── doc/          # Documentation and datasheets
└── paperflux/    # Project metadata
```

## Features

- **GitHub Statistics**: Displays user profile, repositories, commits, stars, forks, and more
- **7-Day Activity**: Shows commit activity and contributions over the last week
- **GraphQL Integration**: Uses GitHub's GraphQL API for accurate contribution metrics
- **Thermal Printer Format**: Generates 384px wide black & white images optimized for thermal printers
- **Docker Support**: Easy deployment with Docker and Docker Compose
- **RESTful API**: Simple HTTP endpoints for generating tickets
- **Custom Hardware**: ESP32-C3 based board with USB-C Power Delivery

## Tech Stack

### Web Application
- **Framework**: Sinatra (Ruby)
- **Server**: Puma
- **Browser automation**: Ferrum (headless Chrome)
- **Image processing**: MiniMagick (ImageMagick)
- **APIs**: GitHub REST API + GraphQL
- **Deployment**: Docker / Kamal

### Firmware
- **MCU**: ESP32-C3 (SparkFun Pro Micro ESP32-C3)
- **Framework**: Arduino via PlatformIO
- **Libraries**:
  - Adafruit Thermal Printer Library
  - AP33772S USB-C PD 3.1 driver
  - NetworkHelper for WiFi management

### Hardware (ECAD)
- **Tool**: KiCAD
- **MCU**: ESP32-C3-WROOM-02
- **USB-C Power Delivery**: AP33772S
- **DC-DC conversion**: AP63203
- **PCB**: 4-layer design

## Getting Started

For installation, configuration, and deployment instructions, see the [Web Application README](web/README.md).

**Quick start:**
```bash
cd web
cp .env.example .env
# Edit .env and add your GITHUB_TOKEN
docker-compose up -d
```

## Documentation

| Document | Description |
|----------|-------------|
| [web/README.md](web/README.md) | Complete web application guide |
| [web/DEPLOYMENT.md](web/DEPLOYMENT.md) | Detailed deployment guide (Docker, Kamal) |
| [doc/ibom/ibom.html](doc/ibom/ibom.html) | Interactive Bill of Materials |
| [doc/datasheets/](doc/datasheets/) | Component datasheets |

## Credits

Built with:
- [Sinatra](http://sinatrarb.com/) - Web framework
- [Ferrum](https://github.com/rubycdp/ferrum) - Headless Chrome driver
- [MiniMagick](https://github.com/minimagick/minimagick) - Image processing
- [GitHub API](https://docs.github.com/en/rest) - User and repository data
- [PlatformIO](https://platformio.org/) - Embedded development
- [KiCAD](https://www.kicad.org/) - Electronic design

---

## Commit Convention

To maintain a clear and structured history, commit messages must follow this convention:

**type**(**scope**): **description**

### 1. Type

The type describes the nature of the change:

- **feat**: New feature
- **fix**: Bug fix
- **style**: Formatting, indentation, renaming, with no impact on logic
- **refactor**: Code or schematic refactoring without adding or fixing functionality
- **perf**: Performance improvements
- **test**: Adding or updating tests
- **build**: Build system or dependency changes
- **ci**: Continuous integration changes (workflow, actions, etc.)
- **chore**: Other changes that do not modify the product itself

### 2. Scope

The scope specifies the area affected by the commit:

- **ecad**: Schematics, PCB, electronic components
- **mcad**: 3D modeling, mechanics, enclosure
- **fw**: Embedded firmware (low-level software)
- **sw**: Software (applications, PC or web tools)
- **web**: Web application (server, API, deployment)
- **doc**: User or developer documentation
- **repo**: Repository structure, scripts, configuration

### 3. Description

- Short and imperative (e.g., *"add status LED"* rather than *"added status LED"*).
- Use either English or French, but stay consistent across the project.

### Examples

```
feat(ecad): add USB-C connector to the schematic
fix(fw): fix key debounce issue
feat(web): add health check endpoint
docs(repo): add commit convention to the README
refactor(sw): simplify macro management
```

---

## License

MIT
