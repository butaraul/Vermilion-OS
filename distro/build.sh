#!/bin/sh
# Builds vermilion-os.iso from Alpine packages. Run as root on x86_64 Alpine.
set -eu
cd "$(dirname "$0")/.."
apk add --no-cache build-base linux-headers \
    grub grub-bios grub-efi xorriso mtools cpio gzip

make vernet

W=$(mktemp -d); R=$W/root
mkdir -p "$R/etc/apk"
cp /etc/apk/repositories "$R/etc/apk/"
cp -r /etc/apk/keys "$R/etc/apk/"
# we write grub.cfg ourselves; the package trigger cannot run in a build root
echo disable_trigger=1 > "$R/etc/update-grub.conf"
apk add --root "$R" --initdb --no-cache $(grep -v '^#' distro/packages)

install -Dm755 vernet "$R/usr/local/bin/wifi"
ln -sf wifi "$R/usr/local/bin/net"
install -Dm755 distro/neofetch "$R/usr/local/bin/neofetch"
install -Dm644 distro/gecko.txt "$R/usr/share/vermilion/gecko.txt"
install -Dm644 distro/fastfetch.jsonc "$R/usr/share/vermilion/fastfetch.jsonc"
install -Dm644 distro/fastfetch.jsonc "$R/etc/xdg/fastfetch/config.jsonc"
install -Dm644 distro/prompt.sh "$R/etc/bash/vermilion.sh"
install -Dm755 distro/install-vermilion "$R/usr/local/sbin/install-vermilion"
install -Dm755 distro/verminstall distro/vermove -t "$R/usr/local/bin/"
install -Dm755 distro/net.start "$R/etc/local.d/net.start"
install -Dm755 distro/wifisim "$R/etc/local.d/wifisim.start"
echo vermilion > "$R/etc/hostname"
printf 'Vermilion OS \\r (\\l)\n\n' > "$R/etc/issue"
echo "Welcome to Vermilion OS" > "$R/etc/motd"
# our own identity; the hook puts it back if a package upgrade overwrites it
install -Dm755 distro/vermilion-identity "$R/etc/apk/commit_hooks.d/vermilion-identity"
"$R/etc/apk/commit_hooks.d/vermilion-identity" post-commit "$R"
printf 'auto lo\niface lo inet loopback\n' > "$R/etc/network/interfaces"

# XFCE desktop
D=distro/desktop
install -Dm644 distro/wallpaper.png "$R/usr/share/backgrounds/vermilion.png"
install -Dm644 $D/lightdm-gtk-greeter.conf "$R/etc/lightdm/lightdm-gtk-greeter.conf"
install -Dm644 $D/gtk.css "$R/etc/skel/.config/gtk-3.0/gtk.css"
install -Dm644 $D/xsettings.xml "$R/etc/skel/.config/xfce4/xfconf/xfce-perchannel-xml/xsettings.xml"
install -Dm644 $D/terminalrc "$R/etc/skel/.config/xfce4/terminal/terminalrc"
install -Dm755 $D/vermilion-wallpaper "$R/usr/local/bin/vermilion-wallpaper"
install -Dm644 $D/vermilion-autostart.desktop "$R/etc/xdg/autostart/vermilion-wallpaper.desktop"
install -Dm644 $D/vermilion-wifi.desktop "$R/usr/share/applications/vermilion-wifi.desktop"
# live user, logged in automatically
chroot "$R" adduser -D -s /bin/bash live
chroot "$R" passwd -u live || true
for g in wheel netdev audio video input; do chroot "$R" addgroup live $g || true; done
mkdir -p "$R/etc/doas.d" "$R/etc/lightdm/lightdm.conf.d"
echo 'permit nopass live' > "$R/etc/doas.d/live.conf"
printf '[Seat:*]\nautologin-user=live\nautologin-session=xfce\n' > "$R/etc/lightdm/lightdm.conf.d/50-live.conf"
chroot "$R" addgroup -S autologin 2>/dev/null || true
chroot "$R" addgroup live autologin

# live system: log straight into the shell on the screen; serial port for debugging
sed -i 's|^tty1::.*|tty1::respawn:/bin/login -f root|' "$R/etc/inittab"
echo 'ttyS0::respawn:/sbin/getty -L 115200 ttyS0 vt100' >> "$R/etc/inittab"
sed -i 's|^\(root:.*\):[^:]*$|\1:/bin/bash|' "$R/etc/passwd"
ln -sf /sbin/init "$R/init"

svc() { level=$1; shift; mkdir -p "$R/etc/runlevels/$level"; for s; do ln -sf "/etc/init.d/$s" "$R/etc/runlevels/$level/$s"; done; }
svc sysinit devfs dmesg udev udev-trigger udev-settle
svc boot modules sysctl hostname bootmisc syslog networking hwclock
svc default local ntpd alsa acpid dbus elogind lightdm
svc shutdown mount-ro killprocs savecache

mkdir -p "$W/iso/boot/grub"
cp "$R"/boot/vmlinuz-lts "$W/iso/boot/vmlinuz"
# keep one copy of the kernel for install-vermilion
mkdir -p "$R/usr/share/vermilion"
cp "$R"/boot/vmlinuz-lts "$R/usr/share/vermilion/"
rm -rf "$R"/boot/vmlinuz* "$R"/boot/initramfs*
(cd "$R" && find . | cpio -o -H newc | gzip -6) > "$W/iso/boot/initramfs.img"
cp distro/grub.cfg "$W/iso/boot/grub/"
grub-mkrescue -o vermilion-os.iso "$W/iso"
rm -rf "$W"
echo ">>> vermilion-os.iso built <<<"
