# System files

Most games run without any files from a console. A few games and the HOME Menu need some of the 3DS's
own system files, such as its fonts and system archives. Fusion3DS comes with none of them: they belong
to Nintendo and may not be shared. You need your own console to get them.

The Azahar project makes a homebrew program for this, the
[Azahar Artic Setup Tool](https://github.com/azahar-emu/ArticSetupTool). It sends the data from your 3DS to
an emulator over your network, and the emulator then gets the system files from Nintendo's servers.

## This does not work in 0.3.0 yet

*File > Set Up System Files* needs two kinds of keys:

- **The keys of your own console, in a keys file.** Fusion3DS comes with none. It looks for the file in its
  user folder, as `sysdata/keys.txt`. On a PC, *File > Open Fusion3DS Folder* leads to the user folder. On
  Android it is the folder that you chose at the first start.
- **The keys that tell whether a system file is really from Nintendo.** Fusion3DS does not have them, and does
  not take them from a keys file. So a keys file alone is not enough.

Fusion3DS looks for both before it does anything. If something is missing, it says what, and changes
nothing: your system files, the number of the console and its network address stay as they are. Version
0.2.0 removed the system files first and then failed.

Most games do not need any of this.

## How it goes with all keys

This is how it works in a build that has the keys of the second kind.

1. Install the tool on your 3DS. Its page says how, and which Luma3DS version it needs.
2. Start it there. It shows an address.
3. In Fusion3DS, open the menu, choose *File > Set Up System Files* and enter that address.

Everything is taken over from the console first. If a step fails or the connection breaks off, the files,
the number of the console and its network address are as before. Only when all of it has arrived are the
old system files removed and the new ones loaded from Nintendo's servers. If that download breaks off, the
old ones are gone, so start the setup again.

This also copies data that is unique to your console. Do not give your Fusion3DS user folder to others
afterwards, and do not go online with the console and Fusion3DS at the same time.

What you may copy from your own console depends on where you live. Please find that out first.
