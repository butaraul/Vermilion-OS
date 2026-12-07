#!/bin/sh
# Boots the ISO in a VM shaped like a ThinkPad E450: UEFI, Broadwell, 1366x768,
# USB boot stick, SATA disk, HD Audio, wired network.
# (1360 wide, not 1366: QEMU's VGA needs a multiple of 8 or the picture skews.)
# QEMU has no model of the E450's Wi-Fi, Realtek NIC or graphics chip.
set -eu
cd "$(dirname "$0")"
LOCAL=$(ls -d "$HOME"/.triumph-tools/pkgx/qemu.org/v*/bin/qemu-system-x86_64 2>/dev/null | tail -n1)
QEMU=${QEMU:-${LOCAL:-$(command -v qemu-system-x86_64)}}
SHARE=${QEMU_SHARE:-$(dirname "$QEMU")/../share/qemu}
[ -f vermilion-os.iso ] || { echo "vermilion-os.iso not found - build it first"; exit 1; }
[ -f e450-disk.qcow2 ] || "$(dirname "$QEMU")/qemu-img" create -f qcow2 e450-disk.qcow2 32G
[ -f e450-vars.fd ] || cp "$SHARE/edk2-i386-vars.fd" e450-vars.fd
BOOT_USB=1
[ "${1:-}" = installed ] && BOOT_USB=
exec "$QEMU" -machine q35 -accel tcg,thread=multi -cpu Broadwell -smp 4 -m 4G \
  -drive if=pflash,format=raw,readonly=on,file="$SHARE/edk2-x86_64-code.fd" \
  -drive if=pflash,format=raw,file=e450-vars.fd \
  -device VGA,edid=on,xres=1360,yres=768 \
  -device qemu-xhci -device usb-kbd -device usb-tablet \
  ${BOOT_USB:+-drive if=none,id=stick,format=raw,readonly=on,file=vermilion-os.iso -device usb-storage,drive=stick,bootindex=1} \
  -drive if=none,id=hd,format=qcow2,file=e450-disk.qcow2 -device ide-hd,drive=hd,bus=ide.0,bootindex=2 \
  -nic user,model=e1000e \
  -audiodev coreaudio,id=snd -device intel-hda -device hda-duplex,audiodev=snd \
  -serial mon:stdio
