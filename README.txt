DIRECTORY SURFER v7  -  native AROS file manager (C), Windows 11 Explorer layout
================================================================================
Build (Ubuntu WSL):   bash make_iso.sh   ->  builds DirectorySurfer and an install ISO next to this drawer
Install on SanpOS:    mount the ISO, open it in a Shell and run:   Execute InstallSurfer
                      (it replaces every old copy it finds - SYS:Tools, SYS:Utilities, SYS:Programs, ... - or installs
                      to SYS:Tools if there is none).

NEW in v21

- Right-click > Compress / Decompress.  The old "Zip / Archive..." submenu is gone: the entry says Compress for files and drawers,
  Decompress when every selected item is an archive.  It opens a Zune window with a big zip icon.
    Compress:    pick the format - LhA (the default), Zip, 7z or RAR - the name and, for Zip / 7z / RAR, an optional password
                 (typed twice).  LhA and Zip are built in, no helper program is needed.  7z needs 7za and RAR needs Rar in C: or SYS:Tools;
                 until then those two are shown as "needs the ... program" and the button stays off.
    Decompress:  pick "a new drawer called ..." or "here", and type the password of a protected archive.  Password protected
                 zip files open with the built-in code, 7z and RAR through 7za / UnRAR.  A wrong password asks again.
- LhA / LZH is now built in: it makes and opens -lh5- archives (and opens -lh0- -lh4- -lh6- -lh7-, header levels 0, 1 and 2).
  Empty drawers are kept, .info icons travel with their files.
- Zip passwords use the standard zip encryption (it is not strong).  Use 7z or RAR when the content really needs protecting.
  AES-encrypted zip files from other programs are not opened (use 7z for those).
- Compress and Decompress are greyed out for the important system drawers (C, S, L, Libs, Devs, Fonts, Classes, Storage, WBStartup,
  Rexxc, Prefs, System, Tools, Utilities, Development, Programs, Extras, SanpTrash, SanpOS_System, SanpBackup ...) and everything inside them.
- New setting "Show important system drawers" (off by default): hides .orig files and the boot drawers on the system volume's root.

NEW in v19

- Settings (the gear on the toolbar) now open in their own Zune window: it follows your Zune colours, stays open while you work, and every change applies at once. The RAM Disk, default file browser and classic mode switches and the "Open these files with" choices are all there.
- A drawer that holds a program now shows a segment at the bottom of its page: "This drawer contains a program." with an Execute Program button.
- On the launch card of a program there is a quiet line at the bottom, "Edit more information about the program". It opens a Zune window to edit the file comment, the switches (tool types) in the icon, and the stack size.
- Right-click any file > Info now has an "Edit information..." button: the same comment / switches / stack size window, for every file, not just programs.
- The outline around a program (start file) now takes its two colours from the program's own icon (a little deeper in dark mode), the tag sits inside its icon cell, and the launch card keeps the header, path and Execute button apart.
  * Start file: when a drawer holds a program, the file that launches it is highlighted (a curved colour outline and a small "Execute Program" tag),
    scrolled into view, and named in the status bar.  It is picked from the icons first (a file whose icon is a Tool, or the default tool of a
    document icon), then by name (Foo/Foo, Start, Run, Launch, Main), the execute bit, or being the only program in the drawer.  Installers are
    ranked low.  Drawers with many unrelated programs get no highlight, and AROS / SanpOS system drawers (C, S, Libs, Devs, System, Tools, Utilities, Prefs, Storage, WBStartup ...) are never touched.
  * Double-click (or Enter on) the Execute Program file, or right-click it: a card slides up with
        [ Execute Program ]            the big button (Enter also runs it)
        Pin to menu                    top bar Programs menu (right-click the top bar > Reload bar to show it)
        Pin to SanpOS Bar              the Launcher bar (it reloads by itself; open SanpOS Launcher Settings and Save once if it was never set up)
        Pin to SanpOS sidebar          the side launcher (switch it on: top bar > Side launcher)
        Put shortcut on the Workbench  (the same as Leave Out)
        Open with CLine                CLine in this drawer
    Items that are already pinned show a tick.  Esc or a click outside closes the card.
  * The start file is outlined in a curved ring of colours taken from your Workbench wallpaper; the colours slowly turn.

NEW in v7
  * Right-click > Zip / Archive...
      Add to Zip            built in, works with no extra program (also keeps .info icons and the executable bit)
      Extract here / Extract to new drawer
                            ZIP, TAR, TAR.GZ / TGZ, GZ built in.  RAR, LhA/LZH, 7z, LZX, CAB, ARJ ... use a helper
                            program if installed (UnRAR, LhA, 7za, UnArc in C:, SYS:Tools, SYS:Utilities).
      Add to LhA / Add to 7z shown only when LhA / 7za is installed.
    Existing files are never overwritten (they are skipped and counted). Unsafe names (.. or volume:) are refused.
    The zZ busy pointer shows while zipping, extracting, copying, moving and erasing.
  * New 64 px drawer icon (applied to the program and its .info).
  * Dialogs and menus follow the light / dark theme.
  * Refresh button icon redrawn (it was crooked).
  * Fixed: no more "Please insert volume WBSHORTCUTS" requester (virtual places are never looked up as volumes,
    and Surfer never raises DOS volume requesters).

Layout: back/forward/up/refresh, breadcrumb address bar, search, command bar, sidebar (Fast access, Computer,
Workbench shortcuts), details / icons views, status bar.
Keys: Ctrl+C/X/V  F2 rename  Del erase  F5 refresh  Backspace up  Alt+Left/Right history  Ctrl+L address
      Ctrl+F search  Ctrl+A select all  Ctrl+Shift+N new drawer.

Also in v21:
 - The "This drawer contains a program" bar no longer appears for archives, icons, pictures, text and other plain data files.
 - The Compress / Decompress icon is drawn over the window's own colours (dark and light).
 - Meridien_trace.txt, Meridien_theme.txt, AROS.boot and .backdrop at the root of the boot volume are hidden like the other
   important system items, and Compress / Decompress is greyed out for them.

NEW in v22
 - Tabs: Ctrl+T new tab, Ctrl+W close, Ctrl+Tab / Ctrl+Shift+Tab or Ctrl+1..9 switch. Middle click closes a tab, right click
   for its menu, drop items on a tab to move them there. Drawn by Directory Surfer itself (no Zune tab gadgets).
 - Preview: Space shows pictures (PNG, JPEG, GIF, BMP), text, a hex view of other files, a drawer's contents or an archive's contents.
 - Archives open like drawers (zip and LhA): double click one, look around, copy items out, Extract here / Extract everything.
 - Search: Ctrl+Shift+F (or Shift+Enter in the search box) looks in every drawer inside. kind:image size:>1mb ext:png tag:red work too.
   "Recent" lists the last files you opened.
 - Undo: Ctrl+Z undoes rename, move, copy, new drawer, batch rename and delete.
   Delete now moves items to <volume>:SanpTrash (undoable). Shift+Del or Tools > Erase permanently really erases.
 - Batch rename: select several items, Tools > Batch rename.
 - Size and checksums: MD5, SHA-256 and CRC-32 of a file with a compare box; for a drawer, where the space goes.
 - Open with: pick a program, optionally remember it for that ending (Tools > Open with, or the right-click menu).
 - Find duplicates: Tools > Find duplicates in this drawer (same size, then same checksum).
 - Colour tags: red, orange, yellow, green, blue, purple. Kept in the file comment, so the disk must support comments.
 - v22 fixes found by testing: Delete can't touch whole drives; pasting a drawer into itself is refused; cut + paste in the same drawer
   does nothing; undoing a batch rename that shifted or swapped names now restores every name; search says when very long paths were left out.
 - Inside an archive the whole page changes: the address bar gets an accent outline and the archive's own icon (not a drawer),
   an "Inside the archive ..." bar with Extract everything here / Leave archive appears, the page is tinted, and New, Cut,
   Rename, Paste and Delete are greyed out.
 - Text files and rich text documents now open in Quillwork by default (once it is installed in SYS:Tools or SYS:Utilities).
   Quillwork is in the Settings and Open with lists; choose "System default" there to go back. "This drawer is empty." is centred and no longer cut off.
 - Inside an archive: warm orange look (address bar, "Packed: name" bar with a zipper and slider along its edge, a stitched dashed seam
   around the page, light orange wash), plus Extract everything here / Leave archive.
 - SanpOS: (the boot volume's root page): My Workspace first, then your own drawers, then Locale, Prefs, System, Tools, Utilities
   (when sorted by name). The page is locked: nothing can be created, pasted, dropped, moved, renamed, erased, tagged or compressed there.
 - The Workbench tile and sidebar entry use a rendered SanpOS-style monitor icon (wb_icon.h). The SanpOS: root keeps its fixed order even when the list is sorted descending.
