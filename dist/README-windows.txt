Fusion3DS
=========

Fusion3DS is a hybrid: it turns a 3DS game's own code into native code for your device and emulates
the rest of the console. It is based on Azahar, but it is a separate project: please do not report
its problems to Azahar.

This is a test release. Expect problems, and keep copies of saves you care about.


What you need
-------------

- Windows 10 or 11, 64-bit
- A graphics card with OpenGL 4.3 or Vulkan 1.1, and a current driver
- Decrypted dumps of games you own. No games, keys or system files come with Fusion3DS.


Start
-----

1. Unpack the whole folder, somewhere you can write to. "Program Files" is not a good place.
2. Start fusion3ds.exe. Windows may warn that it does not know the program, as it is not signed.
3. Four short pages help with the start: folder, picture, controller, keys. If you skip them, click
   "Add games" and choose the folder with your games.
4. Click a game to see its page, then Launch.

The slider at the top right makes the tiles larger or smaller. A controller works too, as do the
arrow keys, Enter and Esc. "Menu" at the top left has all other options. If you would rather have a
plain list, switch View > Home Screen off there.

Press and hold a tile to pick it up, and drag it where you want it. Drop it on another game to make a
folder of both, or on a folder to put it in. The button with a folder at the top makes an empty one.
Right-click a game or a folder for more, such as taking a game out of its folder.

Settings and saves go to %APPDATA%\Fusion3DS. To keep them next to the program instead, make a
folder named "user" beside fusion3ds.exe before you start it the first time.


Updates
-------

Fusion3DS tells you at the start when there is a new version. "Update now" downloads it, replaces the
files in this folder and starts it. Menu > Help > Check for updates... looks at any time. If you do not
want to be asked, switch it off in Menu > Emulation > Configure > General.

Your saves, settings and recompiled games stay, also in a folder named "user" here. Save states only
load in the version that made them, so save inside your games first.

If your PC goes off in the middle of it and Fusion3DS does not start anymore, download it again, unpack
it, and copy everything inside the new folder into this one. Your saves and settings are not in the
download, so they stay.


Themes
------

Click the Themes button beside the search field. There are ten colors and six styles, each with its
own sounds and music, which you can turn down or off there.

You can also use Nintendo 3DS themes: homebrew ones, or ones you dumped from your own console. Click
"Add themes" or drop the files on the window. It takes a folder or .zip with body_LZ.bin, or a
decrypted .cia, .cci, .3ds, .cxi or .app. Fusion3DS uses the pictures, tile frames, colors, sounds
and music it finds in the theme.


Recompile a game
----------------

Click a game, then Recompile. It takes 3 to 25 minutes for most games, once for each game, and
nothing else has to be installed. Games also run without it, on the usual JIT. If you like, Fusion3DS
recompiles new games while you play them. It asks you once, and the switch is in Menu > Emulation >
Configure > General.

The result is made from your game and holds its code. Do not share it.

A recompiled game can also become a program of its own: right-click it and choose Recompiled Code >
Export This Game. The folder that this makes has the whole game in it, so keep it to yourself.


Picture effects
---------------

Menu > Emulation > Configure > Graphics > Enhancements has Smooth Motion, Widescreen, Ambient
Occlusion, Rim Light, Sun Shadows and Smooth Models. All are off at first. Enhanced turns on all but
Widescreen with one click, together with a higher resolution, and Original turns them off again.
Lighter Effects makes Ambient Occlusion, Rim Light and Sun Shadows less work, for laptops.


One screen
----------

Menu > View > Screen Layout > Overlay shows one screen large with the other on top of it. Drag the
small one anywhere and pull its corners. Hold C to see the lower screen large. Menu > View > Screen
Workshop, while a game runs, cuts pieces out of it and puts them on the big picture.


Report a problem
----------------

https://fusion3ds.app/report/

Say which game and region it is, whether it was recompiled, OpenGL or Vulkan, your graphics card,
and which effects were on. Add the log: Help > Open Log Folder. Read it first, as it can contain
folder names from your PC. Never attach games, keys or recompiled code.


Licence
-------

Fusion3DS is free software under the GPLv3 or any later version, see LICENSE.txt. The source is at
https://github.com/LinkFarore/Fusion3DS, under the tag with the same name as this version. The
licences of other projects' code are in the "licences" folder, and those of the C compiler in
recompiler\compiler. Qt is used under the LGPLv3; its source is at
https://download.qt.io/official_releases/qt/6.10/6.10.3/.

Fusion3DS is not affiliated with or endorsed by Nintendo or the Azahar project.
