Name:           cnotes
Version:        1.3.0
Release:        1%{?dist}
Summary:        Terminal notes for Markdown and Obsidian vaults

License:        MIT AND BSD-2-Clause
URL:            https://github.com/rlaroseII/cnotes
Source0:        %{url}/archive/v%{version}/%{name}-%{version}.tar.gz

BuildRequires:  gcc
BuildRequires:  make
BuildRequires:  ncurses-devel
BuildRequires:  python3
BuildRequires:  diffutils
# Saved sessions open in tmux; the rest are for one feature each, and
# cnotes says what is missing when that feature is used.
Recommends:     tmux
Recommends:     openssh-clients
Suggests:       (wl-clipboard or xclip)
Suggests:       xdg-utils
Suggests:       libnotify
Suggests:       picocom
Suggests:       telnet
Suggests:       freerdp
Suggests:       tigervnc
Suggests:       sqlite
Suggests:       pass
Suggests:       hunspell
Suggests:       git
Suggests:       nmap
Suggests:       tcpdump
Suggests:       bind-utils
Suggests:       mtr
Suggests:       age
Suggests:       chafa

%description
cnotes is a terminal (ncurses) note-taking app for folders of Markdown
files, compatible with Obsidian vaults: wiki and Markdown links,
backlinks, tags, properties, search, daily notes, templates, tasks with
due dates and reminders, and a trash.

It keeps a note for each computer you connect to and opens the session
beside it in tmux: ssh, telnet, serial consoles, and RDP and VNC desktops,
with each visit written into the note. For the help desk and the network:
an inventory with backups and snapshots, a work log and tickets, the
shift's handoff, change records, spreadsheets and reports, database notes,
passwords from your password manager, packet captures, network checks and
nmap scans kept in the notes, and folders published as websites. For
security work: hardening checks, baselines and drift, pending security
updates, evidence from a host in an incident, and vaults for engagements
and cases. First-time setup checks what the features need, cnotes tutorial
teaches the rest in short lessons, and cnotes playground is a vault to try
it in.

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
%license LICENSE LICENSE.cvss
%doc README.md CHANGELOG.md docs/GUIDE.md docs/STABILITY.md
%{_bindir}/%{name}
%{_mandir}/man1/%{name}.1*
%{_datadir}/icons/hicolor/scalable/apps/%{name}.svg
%{_datadir}/bash-completion/completions/%{name}
%{_datadir}/zsh/site-functions/_%{name}

%changelog
* Thu Dec 24 2026 Richard Joseph Larose Jr. <rlaroseII@users.noreply.github.com> - 1.3.0-1
- Release 1.3.0; see CHANGELOG.md

* Thu Dec 10 2026 Richard Joseph Larose Jr. <rlaroseII@users.noreply.github.com> - 1.2.0-1
- Release 1.2.0; see CHANGELOG.md

* Fri Dec 04 2026 Richard Joseph Larose Jr. <rlaroseII@users.noreply.github.com> - 1.1.0-1
- Release 1.1.0; see CHANGELOG.md

* Wed Dec 02 2026 Richard Joseph Larose Jr. <rlaroseII@users.noreply.github.com> - 1.0.0-1
- Release 1.0.0; see CHANGELOG.md

* Mon Nov 30 2026 Richard Joseph Larose Jr. <rlaroseII@users.noreply.github.com> - 0.9.0-1
- Release 0.9.0; see CHANGELOG.md
