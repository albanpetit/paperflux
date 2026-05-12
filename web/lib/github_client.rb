# frozen_string_literal: true

require 'faraday'
require 'json'
require 'date'
require 'time'

# GithubClient - Fetches and computes GitHub statistics
#
# This client uses a combination of GitHub's REST and GraphQL APIs:
# - REST API: For user data, repos, and push event counting
# - GraphQL API: For accurate contribution metrics (commits, PRs, issues, reviews)
#
# Why GraphQL for commits?
# The REST API /users/{username}/events/public doesn't always return the
# 'payload.size' field containing the number of commits per push. The GraphQL
# contributionsCollection provides accurate and reliable data.
class GithubClient
  BASE_URL = 'https://api.github.com'
  GRAPHQL_URL = 'https://api.github.com/graphql'
  DAYS_EN = %w[Sun Mon Tue Wed Thu Fri Sat].freeze

  def initialize(token: nil)
    @token = token || ENV['GITHUB_TOKEN']
    @conn = Faraday.new(url: BASE_URL) do |f|
      f.request :json
      f.response :raise_error
      f.headers['Accept'] = 'application/vnd.github.v3+json'
      f.headers['Authorization'] = "Bearer #{@token}" if @token
      f.headers['User-Agent'] = 'PaperFlux/1.0'
    end

    @graphql_conn = Faraday.new(url: GRAPHQL_URL) do |f|
      f.request :json
      f.headers['Authorization'] = "Bearer #{@token}" if @token
      f.headers['User-Agent'] = 'PaperFlux/1.0'
      f.headers['Content-Type'] = 'application/json'
    end
  end

  def fetch_user(username)
    response = @conn.get("/users/#{username}")
    JSON.parse(response.body)
  rescue Faraday::ResourceNotFound
    nil
  rescue Faraday::Error => e
    warn "[GithubClient] fetch_user failed: #{e.message}"
    nil
  end

  def fetch_repos(username, per_page: 100)
    repos = []
    page = 1

    loop do
      response = @conn.get("/users/#{username}/repos", {
        per_page: per_page,
        page: page,
        sort: 'updated'
      })
      batch = JSON.parse(response.body)
      break if batch.empty?

      repos.concat(batch)
      page += 1
      break if batch.size < per_page
    end

    repos
  rescue Faraday::Error => e
    warn "[GithubClient] fetch_repos failed: #{e.message}"
    []
  end

  def fetch_events(username, per_page: 100)
    events = []
    page = 1
    max_pages = 3 # API limited to 300 events max

    loop do
      response = @conn.get("/users/#{username}/events/public", {
        per_page: per_page,
        page: page
      })
      batch = JSON.parse(response.body)
      break if batch.empty?

      events.concat(batch)
      page += 1
      break if batch.size < per_page || page > max_pages
    end

    events
  rescue Faraday::Error => e
    warn "[GithubClient] fetch_events failed: #{e.message}"
    []
  end

  def fetch_contributions_graphql(username)
    # Calculate dates for the past week
    today = Date.today
    week_start = today - 6

    query = "query($username: String!, $from: DateTime!, $to: DateTime!) { user(login: $username) { contributionsCollection(from: $from, to: $to) { totalCommitContributions totalRepositoryContributions totalPullRequestContributions totalPullRequestReviewContributions totalIssueContributions contributionCalendar { weeks { contributionDays { date contributionCount } } } } } }"

    variables = {
      username: username,
      from: week_start.to_time.utc.iso8601,
      to: (today + 1).to_time.utc.iso8601
    }

    payload = {
      query: query,
      variables: variables
    }

    response = @graphql_conn.post('') do |req|
      req.body = payload.to_json
    end

    data = JSON.parse(response.body)

    if data['errors']
      warn "[GithubClient] GraphQL errors: #{data['errors'].inspect}"
      return nil
    end

    data.dig('data', 'user', 'contributionsCollection')
  rescue Faraday::Error => e
    warn "[GithubClient] fetch_contributions_graphql failed: #{e.message}"
    warn "[GithubClient] Response body: #{e.response&.body}" if e.response
    nil
  rescue StandardError => e
    warn "Unexpected error in GraphQL: #{e.class} - #{e.message}"
    nil
  end

  def compute_weekly_commits(username)
    today = Date.today
    week_start = today - 6 # Last 7 days

    # Initialize 7 days with default values
    daily_commits = {}
    (0..6).each do |i|
      date = week_start + i
      daily_commits[date.to_s] = { day: DAYS_EN[date.wday], commits: 0, date: date }
    end

    # Fetch contributions via GraphQL
    contributions = fetch_contributions_graphql(username)

    if contributions && contributions['contributionCalendar']
      weeks = contributions.dig('contributionCalendar', 'weeks') || []
      weeks.each do |week|
        week['contributionDays'].each do |day|
          date_str = day['date']
          if daily_commits.key?(date_str)
            daily_commits[date_str][:commits] = day['contributionCount'] || 0
          end
        end
      end
    end

    # Return in chronological order
    daily_commits.values.sort_by { |d| d[:date] }
  end

  def compute_contributions_summary(username, events)
    today = Date.today
    week_start = today - 6
    events ||= []

    week_events = events.select do |e|
      next false unless e.is_a?(Hash) && e['created_at']

      begin
        event_time = Time.parse(e['created_at'])
        event_date = event_time.localtime.to_date
        event_date >= week_start && event_date <= today
      rescue ArgumentError, TypeError
        false
      end
    end

    # Count pushes from events (only reliable source)
    push_count = week_events.count { |e| e['type'] == 'PushEvent' }

    # Fetch real contributions via GraphQL
    contributions = fetch_contributions_graphql(username)

    if contributions
      # Use GraphQL data for accurate metrics
      total_commits = contributions['totalCommitContributions'] || 0
      pr_count = contributions['totalPullRequestContributions'] || 0
      issue_count = contributions['totalIssueContributions'] || 0
      review_count = contributions['totalPullRequestReviewContributions'] || 0
    else
      # Fallback to events if GraphQL fails
      total_commits = push_count
      pr_count = week_events.count { |e| e['type'] == 'PullRequestEvent' }
      issue_count = week_events.count { |e| e['type'] == 'IssuesEvent' }
      review_count = week_events.count { |e| e['type'] == 'PullRequestReviewEvent' }
    end

    {
      total_events: week_events.size,
      push_events: push_count,
      pr_events: pr_count,
      issue_events: issue_count,
      review_events: review_count,
      total_commits: total_commits
    }
  end

  def default_weekly_commits
    today = Date.today
    (0..6).map do |i|
      date = today - 6 + i
      { day: DAYS_EN[date.wday], commits: 0, date: date }
    end
  end

  def default_contributions
    {
      total_events: 0,
      push_events: 0,
      pr_events: 0,
      issue_events: 0,
      review_events: 0,
      total_commits: 0
    }
  end

  def compute_stats(user_data, repos_data)
    total_stars = repos_data.sum { |r| r['stargazers_count'] || 0 }
    total_forks = repos_data.sum { |r| r['forks_count'] || 0 }
    languages = repos_data.map { |r| r['language'] }.compact.tally
    top_languages = languages.sort_by { |_, count| -count }.first(5).to_h

    top_repos = repos_data
      .sort_by { |r| -(r['stargazers_count'] || 0) }
      .first(3)
      .map { |r| {
        name: r['name'],
        stars: r['stargazers_count'],
        forks: r['forks_count'],
        language: r['language'],
        size: r['size'],
        created_at: r['created_at'],
        updated_at: r['updated_at']
      } }

    {
      username: user_data['login'],
      name: user_data['name'] || user_data['login'],
      avatar_url: user_data['avatar_url'],
      bio: user_data['bio'],
      location: user_data['location'],
      company: user_data['company'],
      blog: user_data['blog'],
      public_repos: user_data['public_repos'] || 0,
      public_gists: user_data['public_gists'] || 0,
      followers: user_data['followers'] || 0,
      following: user_data['following'] || 0,
      created_at: user_data['created_at'],
      total_stars: total_stars,
      total_forks: total_forks,
      top_languages: top_languages,
      top_repos: top_repos
    }
  end
end
