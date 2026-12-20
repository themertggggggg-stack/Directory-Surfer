# Directory Surfer

A file manager for [AROS](https://aros.org) (made for SanpOS, x86_64 ABIv11), with a Windows 11 Explorer-style layout.

**Status: alpha. Mostly untested on real hardware. Use a virtual machine.**

- Tabs, drawer tree, list and icon views, preview pane, drag and drop, drop tiles
- Archives built in: ZIP, TAR, GZ, LhA/LZH (open them like drawers, extract, create)
- Checksums (MD5, SHA-256, CRC-32), many-item rename, open-with, settings
- Picture preview: PNG, JPEG, GIF, BMP
- Dark and light mode that follows your Zune colours

## Build (Ubuntu / WSL, with the AROS toolchain)

```
bash make_iso.sh            # builds DirectorySurfer and an install ISO
bash make_iso.sh myname     # same, naming the ISO myname.iso
```

In SanpOS, open the ISO drawer in a Shell and run `Execute InstallSurfer`.
`build.sh` expects the AROS toolchain in `~/arosbuilds/` (see the first lines of the script).

## Licence

AROS Public License 1.1 (file `LICENSE`). Copyright (c) 2026 Nazmi Mert Ertas (Matt Ertas).

Open Sans (Apache-2.0) in `osfont.h`. See `NOTICE.txt`.
