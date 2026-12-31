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

## Your own HOME Menu

The HOME Menu does not need the setup above, and no OTP. Copy the system titles of your own 3DS with
GodMode9 as CIA files, decrypted, and install them with *File > Install CIA*. Then start it with *File > Boot
Home Menu*.

## The OTP of your console

The OTP says which console it is. Some online functions and system files that Azahar has loaded for your
console need it. Most games and the HOME Menu do not. In GodMode9, it is on the drive *M: MEMORY VIRTUAL*,
and there are two ways to use it:

- **`otp_dec.mem`** is the OTP without encryption. It needs nothing else.
- **`otp.mem`** is encrypted, and so is an `OTP.bin` from an older program. It also needs `boot9.bin` from the
  same drive.

On a PC, choose the OTP under *Emulation > Configure > System*, at *Real Console Unique Data*. If it is
encrypted, Fusion3DS asks for `boot9.bin`. By hand, or on Android, copy them into the folder `sysdata` of your
user folder, with the names `otp.bin` and `boot9.bin`.

Both files belong to your console. Do not share them, and do not attach them to a report. Fusion3DS comes with
neither: they have to come from your own 3DS.

"Loaded (Cannot Validate Signature)" is what it should say then: the data is there and complete, but Fusion3DS
does not have the key to check who signed it.

Up to version 0.3.0, Fusion3DS said "Missing Crypto Keys" with every OTP.

## The faces of Miis

Games draw Miis from parts such as eyes and hair that are in a system file. Fusion3DS brings parts of its
own, which we drew ourselves, so Miis have faces without that file. If you prefer the original ones, take
them from your own 3DS:

1. With a program such as GodMode9, open the system title `0004009B00010202` and copy the file `CFL_Res.dat`
   from its RomFS to your computer or phone.
2. In Fusion3DS, choose *File > Mii Faces* and then that file. On Android, it is on the page *System Files*.

The same page goes back to our own faces. The Miis themselves are the same with both. If that system title
is installed in Fusion3DS, games use it by themselves.

## What is allowed

What you may copy from your own console depends on where you live. Please find that out first.
