# frozen_string_literal: true

require 'ferrum'
require 'mini_magick'
require 'erb'
require 'fileutils'
require 'tmpdir'
require 'securerandom'
require 'tempfile'

class TicketGenerator
  TICKET_WIDTH = 384
  TEMPLATES_DIR = File.expand_path('../templates', __dir__)

  def initialize(template: 'ticket.html.erb')
    @template_path = File.join(TEMPLATES_DIR, template)
    @browser = nil
  end

  def generate(stats)
    html_content = render_template(stats)
    png_path = html_to_png(html_content)
    convert_to_thermal(png_path)
  end

  def shutdown
    @browser&.quit
    @browser = nil
  end

  private

  def render_template(stats)
    # Prepare assets paths for file:// protocol (used by Ferrum)
    base_dir = File.expand_path('..', File.dirname(@template_path))
    assets = {
      logo: File.join(base_dir, 'public', 'images', 'github-logo.png')
    }

    template = File.read(@template_path)
    erb = ERB.new(template)
    context = TemplateContext.new(stats, assets)
    erb.result(context.get_binding)
  end

  def html_to_png(html_content)
    browser = get_browser
    page = browser.create_page

    # Set viewport to ticket width
    page.set_viewport(width: TICKET_WIDTH, height: 800)

    # Save HTML to temp file and navigate to it (more reliable than page.content=)
    html_file = Tempfile.new(['ticket_html', '.html'], Dir.tmpdir)
    html_file.chmod(0600)
    html_file.write(html_content)
    html_file.flush

    page.go_to("file://#{html_file.path}")

    # Wait for DOM to be ready
    page.evaluate('document.readyState')
    sleep 0.5

    # Get the actual body height for full-page screenshot
    body_height = page.evaluate('document.body ? document.body.scrollHeight : 800') || 800
    page.set_viewport(width: TICKET_WIDTH, height: [body_height, 100].max)

    # Take screenshot to temp file
    png_file = Tempfile.new(['ticket', '.png'], Dir.tmpdir)
    png_file.chmod(0600)
    png_file.close
    page.screenshot(path: png_file.path, full: true)

    page.close
    html_file.close
    html_file.unlink

    png_file.path
  end

  def convert_to_thermal(png_path)
    image = MiniMagick::Image.open(png_path)

    # # Ensure exact width of 384 pixels
    image.resize "#{TICKET_WIDTH}x"

    # # Convert to pure black and white (1-bit)
    image.combine_options do |c|
      c.colorspace 'Gray'
      c.threshold '50%'
      c.depth 1
      c.type 'Bilevel'
    end

    image.format 'png'
    blob = image.to_blob

    # Cleanup temp file atomically
    File.unlink(png_path)

    blob
  end

  def get_browser
    @browser ||= Ferrum::Browser.new(
      headless: true,
      browser_options: {
        'no-sandbox': true,
        'disable-gpu': true,
        'disable-dev-shm-usage': true,
        'disable-web-security': true,
        'font-render-hinting': 'none'
      },
      timeout: 30,
      window_size: [TICKET_WIDTH, 800]
    )
  end

  # Context class for ERB template rendering
  class TemplateContext
    def initialize(stats, assets = {})
      @stats = stats
      @assets = assets
    end

    def stats
      @stats
    end

    def assets
      @assets
    end

    def get_binding
      binding
    end

    def format_number(num)
      return '0' if num.nil? || num == 0

      if num >= 1_000_000
        "#{(num / 1_000_000.0).round(1)}M"
      elsif num >= 1_000
        "#{(num / 1_000.0).round(1)}K"
      else
        num.to_s
      end
    end

    def truncate(text, max_length)
      return '' if text.nil?
      return text if text.length <= max_length

      "#{text[0...(max_length - 3)]}..."
    end

    def format_size(kb)
      return '0KB' if kb.nil? || kb == 0

      if kb >= 1024
        "#{(kb / 1024.0).round(1)}MB"
      else
        "#{kb}KB"
      end
    end

    def format_age(created_at)
      return 'N/A' if created_at.nil?

      begin
        created_time = Time.parse(created_at)
        days = ((Time.now - created_time) / 86400).to_i

        if days >= 365
          years = (days / 365.0).round(1)
          "#{years}y"
        elsif days >= 30
          months = (days / 30).round
          "#{months}mo"
        else
          "#{days}d"
        end
      rescue ArgumentError, TypeError
        'N/A'
      end
    end

    def get_motivation_emoji(stats)
      stars = stats[:total_stars] || 0
      followers = stats[:followers] || 0
      score = stars + (followers * 2)

      if score >= 10_000
        '🏆'
      elsif score >= 1_000
        '🔥'
      elsif score >= 100
        '⭐'
      elsif score >= 10
        '🚀'
      else
        '💪'
      end
    end

    def get_motivation_text(stats)
      stars = stats[:total_stars] || 0
      followers = stats[:followers] || 0
      score = stars + (followers * 2)

      if score >= 10_000
        'LEGENDAIRE!'
      elsif score >= 1_000
        'INCROYABLE!'
      elsif score >= 100
        'EXCELLENT!'
      elsif score >= 10
        'EN ROUTE!'
      else
        'CONTINUE!'
      end
    end

    def get_motivation_sub(stats)
      stars = stats[:total_stars] || 0
      followers = stats[:followers] || 0
      score = stars + (followers * 2)

      if score >= 10_000
        'Vous etes une star de GitHub'
      elsif score >= 1_000
        'Vous etes en feu!'
      elsif score >= 100
        'Belle progression'
      elsif score >= 10
        'Continuez comme ca'
      else
        'Chaque commit compte'
      end
    end
  end
end
