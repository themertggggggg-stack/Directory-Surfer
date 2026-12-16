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

PolyForm Noncommercial License 1.0.0 plus Additional Terms (file `LICENSE`):

- Free to use, study and change. No selling, no commercial use.
- Free (no-charge) distros, including AROS-based ones, may ship it, modified or not.
- The name **Directory Surfer** and the credit to NAZMERTSdev (Matt Ertas) must stay.
- If you distribute a modified version you must publish your changes under the same licence.

Open Sans (Apache-2.0) in `osfont.h`. See `NOTICE.txt`.
