# Homebrew formula. For a tap: copy to Formula/cnotes.rb in a repository
# named homebrew-cnotes, then: brew install rlaroseII/cnotes/cnotes
class Cnotes < Formula
  desc "Terminal notes for Markdown and Obsidian vaults"
  homepage "https://github.com/rlaroseII/cnotes"
  url "https://github.com/rlaroseII/cnotes/archive/refs/tags/v1.3.0.tar.gz"
  # make dist prints this release's value, once the tag is there
  sha256 "0000000000000000000000000000000000000000000000000000000000000000"
  license all_of: ["MIT", "BSD-2-Clause"]
  head "https://github.com/rlaroseII/cnotes.git", branch: "main"

  depends_on "ncurses"

  def install
    ncurses = Formula["ncurses"].opt_prefix
    system "make", "CPPFLAGS=-I#{ncurses}/include -D_POSIX_C_SOURCE=200809L -MMD -MP",
                   "LDFLAGS=-L#{ncurses}/lib"
    system "make", "install", "PREFIX=#{prefix}",
                   "BASHCOMPDIR=#{bash_completion}", "ZSHCOMPDIR=#{zsh_completion}"
  end

  test do
    assert_match version.to_s, shell_output("#{bin}/cnotes --version")
    (testpath/"Note.md").write("# Note\n[[Other]]\n")
    assert_match "Other", shell_output("#{bin}/cnotes --vault #{testpath} check 2>&1", 1)
  end
end
