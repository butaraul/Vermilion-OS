# Vermilion OS

[![License: GPL v2](https://img.shields.io/badge/License-GPL%20v2-blue.svg)](LICENSE)

It is solely meant for experimenting, if you decide to use it for daily use, you do you.

## About

An independent distro built from Alpine Linux packages (no Debian or Ubuntu parts), with an XFCE desktop and standard bash.

- `verminstall <app>` and `vermove <app>` add and remove software (Alpine's apk underneath); OpenRC manages services
- XFCE desktop; "Wi-Fi Setup" is in the applications menu
- `wifi` connects to Wi-Fi, `net` shows the connection, Firefox browses; `neofetch` shows system info
- `install-vermilion` installs to disk with user accounts (**erases the whole disk**)
- Target: ThinkPad E450, UEFI, Secure Boot off

## Building

On x86_64 Alpine as root: `make iso`. Or push to GitHub and download the ISO from Actions.

## Testing on a Mac

`./run-qemu.sh` boots the ISO; `./run-qemu.sh installed` boots the virtual disk.
For Wi-Fi testing pick the "simulated Wi-Fi" boot entry, run `wifi`, join `VermilionSim` with password `vermilion123`.
This tests the software only, not the laptop's real Wi-Fi card.

## USB stick

`sudo dd if=vermilion-os.iso of=/dev/rdiskN bs=4m` (check N with `diskutil list`; the stick is erased).
