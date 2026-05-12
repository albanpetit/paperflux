# frozen_string_literal: true

require 'dotenv'
Dotenv.overload('.env')  # Force override existing env variables

require 'sinatra'
require 'json'
require_relative 'lib/github_client'
require_relative 'lib/ticket_generator'

# Sessions (required by Rack::Protection::SessionHijacking)
set :session_secret, ENV.fetch('SESSION_SECRET')
enable :sessions

# Security headers
use Rack::Protection
use Rack::Protection::RemoteToken
use Rack::Protection::SessionHijacking
use Rack::Protection::XSSHeader
use Rack::Protection::FrameOptions

# Server configuration
set :bind, '0.0.0.0'
set :port, ENV.fetch('PORT', 4568)
set :public_folder, File.join(File.dirname(__FILE__), 'public')
set :server, :puma

# Production settings
configure :production do
  set :show_exceptions, false
  set :dump_errors, false
  set :raise_errors, false
end

# Development settings
configure :development do
  set :show_exceptions, true
end

# Enable logging
configure do
  enable :logging
end

VALID_USERNAME = /\A[a-zA-Z0-9_-]{1,39}\z/

def validate_username!(username)
  halt 400, { 'Content-Type' => 'application/json' }, { error: 'Invalid username' }.to_json unless username.match?(VALID_USERNAME)
end

# Singleton generator to reuse browser instance
$generator = nil

def ticket_generator
  $generator ||= TicketGenerator.new
end

# Cleanup on shutdown
at_exit do
  $generator&.shutdown
end

get '/' do
  content_type :json
  {
    service: 'PaperFlux',
    description: 'GitHub stats thermal printer ticket generator',
    endpoints: {
      '/ticket/:username' => 'Generate a ticket image for a GitHub user',
      '/ticket/:username.png' => 'Same as above (explicit PNG format)',
      '/preview/:username' => 'Preview the HTML template (for debugging)',
      '/health' => 'Health check endpoint'
    }
  }.to_json
end

get '/health' do
  content_type :json
  { status: 'ok' }.to_json
end

# Debug endpoint to see raw events
get '/debug/:username' do
  validate_username!(params[:username])
  content_type :json
  client = GithubClient.new
  events = client.fetch_events(params[:username]) || []

  today = Date.today
  week_start = today - 6

  push_events = events.select { |e| e['type'] == 'PushEvent' }

  # Filter events for the current week
  week_push_events = push_events.select do |e|
    begin
      event_date = Time.parse(e['created_at']).localtime.to_date
      event_date >= week_start && event_date <= today
    rescue ArgumentError, TypeError
      false
    end
  end

  # Calculate total commits
  total_commits_in_week = week_push_events.sum { |e| e.dig('payload', 'size') || 0 }

  graphql_data = client.fetch_contributions_graphql(params[:username])

  {
    total_events: events.size,
    push_events_count: push_events.size,
    week_push_events_count: week_push_events.size,
    total_commits_in_week: total_commits_in_week,
    date_range: {
      today: today.to_s,
      week_start: week_start.to_s
    },
    graphql_total_commits: graphql_data ? graphql_data['totalCommitContributions'] : nil,
    weekly_commits_data: client.compute_weekly_commits(params[:username]),
    contributions_summary: client.compute_contributions_summary(params[:username], events),
    push_events_detailed: week_push_events.map do |e|
      {
        created_at: e['created_at'],
        parsed_date: Time.parse(e['created_at']).localtime.to_date.to_s,
        repo: e.dig('repo', 'name'),
        size: e.dig('payload', 'size'),
        distinct_size: e.dig('payload', 'distinct_size'),
        commits_array_length: e.dig('payload', 'commits')&.size
      }
    end
  }.to_json
end

get '/ticket/:username.png' do
  validate_username!(params[:username])
  generate_ticket(params[:username])
end

get '/ticket/:username' do
  validate_username!(params[:username])
  generate_ticket(params[:username])
end

# Debug endpoint to preview HTML
get '/preview/:username' do
  validate_username!(params[:username])
  stats = fetch_github_stats(params[:username])
  return if stats.nil?

  # Prepare assets for preview (use HTTP paths)
  assets = {
    logo: '/images/github-logo.png'
  }

  content_type :html
  template_path = File.join(File.dirname(__FILE__), 'templates', 'ticket.html.erb')
  template = File.read(template_path)
  erb = ERB.new(template)
  context = TicketGenerator::TemplateContext.new(stats, assets)
  erb.result(context.get_binding)
end

def fetch_github_stats(username)
  client = GithubClient.new
  user_data = client.fetch_user(username)

  if user_data.nil?
    halt 404, { 'Content-Type' => 'application/json' }, { error: 'User not found' }.to_json
  end

  repos_data = client.fetch_repos(username) || []
  events_data = client.fetch_events(username) || []

  stats = client.compute_stats(user_data, repos_data)

  # Ensure weekly_commits always has 7 days of data (using GraphQL)
  weekly_commits = client.compute_weekly_commits(username)
  stats[:weekly_commits] = weekly_commits.empty? ? client.default_weekly_commits : weekly_commits

  # Ensure contributions always has all required keys (using GraphQL)
  contributions = client.compute_contributions_summary(username, events_data)
  stats[:contributions] = contributions || client.default_contributions

  stats
end

def generate_ticket(username)
  stats = fetch_github_stats(username)
  return if stats.nil?

  image_data = ticket_generator.generate(stats)

  content_type 'image/png'
  cache_control :public, max_age: 300
  image_data
rescue => e
  logger.error "Error generating ticket for #{username}: #{e.message}"
  logger.error e.backtrace.join("\n")
  halt 500, { 'Content-Type' => 'application/json' }, { error: 'Internal server error', message: 'Failed to generate ticket' }.to_json
end

# Error handlers
error 404 do
  content_type :json
  { error: 'Not found', message: 'The requested resource was not found' }.to_json
end

error 500 do
  content_type :json
  { error: 'Internal server error', message: 'An unexpected error occurred' }.to_json
end

error do
  content_type :json
  { error: 'Error', message: env['sinatra.error']&.message || 'An error occurred' }.to_json
end
