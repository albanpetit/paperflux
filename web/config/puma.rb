# Puma configuration file for PaperFlux

# Load app.rb for Sinatra application
require_relative '../app'

# Number of worker processes
# Set to 0 in development, 2-4 in production depending on CPU cores
workers ENV.fetch("WEB_CONCURRENCY") { 2 }

# Number of threads per worker
# Recommended: 5 threads per worker for I/O bound applications
threads_count = ENV.fetch("PUMA_THREADS") { 5 }
threads threads_count, threads_count

# Bind to all interfaces
bind "tcp://0.0.0.0:#{ENV.fetch('PORT') { 4568 }}"

# Environment
environment ENV.fetch("RACK_ENV") { "production" }

# Preload application for faster worker spawn times
preload_app!

# Note: In Docker, stdout/stderr are captured by the Docker log driver (json-file).
# No need to redirect to files or manage PID/state files.

# Enable graceful restart
# on_worker_boot do
#   # Worker specific setup for Rails applications
# end

# before_fork do
#   # Clean up connections before forking
# end

# Allow puma to be restarted by `rails restart` command
plugin :tmp_restart
