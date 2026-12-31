# Built from a checkout of the repository, not from a source tarball:
# run packaging/rpm/build-rpm.sh.

# Stripping would break the .NET launcher of the C# language server.
%global debug_package %{nil}
%global __strip /bin/true
%global _build_id_links none

Name:           godot-paradoxware
Version:        %{pkg_version}
Release:        %{pkg_release}
Summary:        Godot editor with C#, Blood scripting, a Scintilla code editor and Claude Code support
License:        MIT
URL:            https://github.com/kramlat/godot-paradoxware-edition
ExclusiveArch:  x86_64

BuildRequires:  git python3 python3-zstandard scons pkgconfig gcc-c++ libstdc++-static libatomic-static
BuildRequires:  libX11-devel libXcursor-devel libXrandr-devel libXinerama-devel libXi-devel
BuildRequires:  wayland-devel mesa-libGL-devel mesa-libGLU-devel alsa-lib-devel
BuildRequires:  pulseaudio-libs-devel libudev-devel dotnet-sdk-10.0

# Godot loads most of these while running, so they are listed by hand.
AutoReqProv:    no
Requires:       alsa-lib clang dbus-libs dotnet-sdk-10.0 fontconfig hicolor-icon-theme
Requires:       libglvnd-glx libstdc++ libX11 libXcursor libXi libXinerama libXrandr
Requires:       pulseaudio-libs systemd-libs vulkan-loader
Recommends:     speech-dispatcher

%description
A build of the Godot editor, with C#, that also runs node scripts written in
Blood, edits code in Scintilla with C# completion and error marking, and lets
Claude Code work with the open project.

%build
%{checkout}/build.sh

%install
%{checkout}/packaging/install.sh %{buildroot}

%files
%{_prefix}/lib/godot-paradoxware
%{_bindir}/godot-paradoxware
%{_bindir}/godot-paradoxware-claude
%{_datadir}/applications/godot-paradoxware.desktop
%{_datadir}/icons/hicolor/scalable/apps/godot-paradoxware.svg
%{_datadir}/licenses/godot-paradoxware
