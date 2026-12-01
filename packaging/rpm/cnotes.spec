Name:           cnotes
Version:        0.9.0
Release:        1%{?dist}
Summary:        Terminal notes for Markdown and Obsidian vaults

License:        MIT
URL:            https://github.com/rlaroseII/cnotes
Source0:        %{url}/archive/v%{version}/%{name}-%{version}.tar.gz

BuildRequires:  gcc
BuildRequires:  make
BuildRequires:  ncurses-devel
BuildRequires:  python3
BuildRequires:  diffutils
Recommends:     tmux
Suggests:       xclip
Suggests:       wl-clipboard
Suggests:       libnotify

%description
cnotes is a terminal (ncurses) note-taking app for folders of Markdown
files, compatible with Obsidian vaults: wiki and Markdown links,
backlinks, tags, properties, search, daily notes, templates, tasks with
due dates and reminders, a trash, and cnotes ssh, which opens an SSH
session in tmux with that host's note beside it.

%prep
%autosetup

%build
%make_build CFLAGS="%{optflags}" LDFLAGS="%{build_ldflags}"

%install
%make_install PREFIX=%{_prefix}

%check
./%{name} --version
CNOTES_NO_BUILD=1 sh tests/test_core.sh

%files
%license LICENSE
%doc README.md CHANGELOG.md docs/GUIDE.md docs/STABILITY.md
%{_bindir}/%{name}
%{_mandir}/man1/%{name}.1*
%{_datadir}/icons/hicolor/scalable/apps/%{name}.svg
%{_datadir}/bash-completion/completions/%{name}
%{_datadir}/zsh/site-functions/_%{name}

%changelog
* Mon Nov 30 2026 Richard Joseph Larose Jr. <rlaroseII@users.noreply.github.com> - 0.9.0-1
- Release 0.9.0; see CHANGELOG.md
