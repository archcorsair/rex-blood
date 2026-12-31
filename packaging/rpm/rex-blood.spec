# Builds from dist/rex-blood-VERSION-ARCH.tar.gz through packaging/rpm/build. One package for Fedora, RHEL 9 and openSUSE:
# rpm finds the libraries the program links to by their file names, which are the same on all of them.
Name: rex-blood
Version: @VERSION@
Release: 1
Summary: Unofficial native client for Rex terminal servers
# The licenses of the code it includes are installed below.
License: MIT
URL: https://github.com/archcorsair/rex-blood
Source0: rex-blood-%{version}-%{_target_cpu}.tar.gz
ExclusiveArch: x86_64 aarch64
# Loaded while the program runs, so rpm does not find it.
Requires: libvulkan.so.1()(64bit)
Requires: xdg-utils
Requires: hicolor-icon-theme
# The font the program falls back to. Without a fixed-width one, terminals are unreadable. The second name is openSUSE's.
Requires: (dejavu-sans-mono-fonts or dejavu-fonts)
# Only Fedora and RHEL have a package of this name. openSUSE picks the drivers for the graphics card by itself.
Recommends: mesa-vulkan-drivers
Suggests: openssh-clients
Suggests: polkit
# The bundled library is for this program alone.
%global __provides_exclude_from ^/usr/lib/rex-blood/
%global __requires_exclude ^libwgpu_native\\.so
# The files stay as they are in the tarball.
%global debug_package %{nil}
%global __os_install_post %{nil}

%description
Opens the sessions, tabs and panes of Rex terminal servers in a window drawn
on the GPU. Needs a Vulkan driver and, on a PC, a CPU with x86-64-v3.

%prep
%setup -q -n rex-blood-%{version}-%{_target_cpu}

%install
install -Dm755 rex-blood %{buildroot}/usr/bin/rex-blood
install -Dm755 lib/libwgpu_native.so %{buildroot}/usr/lib/rex-blood/libwgpu_native.so
install -Dm644 share/io.github.archcorsair.RexBlood.desktop -t %{buildroot}/usr/share/applications
install -Dm644 share/io.github.archcorsair.RexBlood.policy -t %{buildroot}/usr/share/polkit-1/actions
# Tells the app that it can update itself with dnf or zypper.
echo rpm | install -Dm644 /dev/stdin %{buildroot}/usr/lib/rex-blood/package
(cd share && find icons -type f -exec install -Dm644 {} %{buildroot}/usr/share/{} \;)
install -Dm644 share/rex-blood/sounds/* -t %{buildroot}/usr/share/rex-blood/sounds
install -Dm644 share/licenses/* -t %{buildroot}/usr/share/licenses/rex-blood
install -Dm644 share/BUILD-INFO -t %{buildroot}/usr/share/doc/rex-blood

%files
/usr/bin/rex-blood
/usr/lib/rex-blood
/usr/share/applications/io.github.archcorsair.RexBlood.desktop
/usr/share/polkit-1/actions/io.github.archcorsair.RexBlood.policy
/usr/share/icons/hicolor/*/apps/io.github.archcorsair.RexBlood*.png
/usr/share/rex-blood
/usr/share/licenses/rex-blood
/usr/share/doc/rex-blood
