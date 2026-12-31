# Status

What has been run, on what, and what came out. Kept up to date as things change.

## The hybrid CPU

`src/fusion/cpu/arm_recomp.cpp` runs a title's recompiled library and hands whatever has no recompiled
code to FastInterp, a block at a time, until it reaches recompiled code again. Without a library the
title runs on Azahar's own CPUs as before.

### The Legend of Zelda: A Link Between Worlds (USA)

- 25,124 functions recompiled. All but 134 were found from the dump alone. The rest came from
  `tools/recompiler/hints.txt`, the addresses 3dsrecomp's users found by playing. Set
  `RECOMP_NO_LIST` to build without that list, as for a game nobody has played yet.
- Plays from boot through the title screen, making a save file and the opening scenes to the first
  room, for 9,000 refreshes with scripted buttons and Azahar's software renderer. Pictures at three
  points of that run show the same scenes as Azahar's JIT and interpreter.
- 99.9% of the time the game's code takes on the console's clock was spent in recompiled code.

- Loading a save state replays the same pictures.
- Windows, i5-12600K: 2.9 s in the game's code, against 5.4 s with the JIT and 16.7 s with the
  interpreter, in one run of each.

### Twenty game files

Each was recompiled from the dump alone (`RECOMP_NO_LIST`) and played with a script of buttons for
6,000 refreshes, about 100 seconds, on an i5-12600K with Windows 10. That covers title screens,
menus and first scenes, not more. Seconds are the time spent in the game's code, one run each.

| Game | Recompiled | JIT | Interpreted |
| --- | --- | --- | --- |
| Animal Crossing: New Leaf | 1.18 | 2.96 | 0.09% |
| Bravely Default | 2.29 | 4.26 | 0.40% |
| Fire Emblem Awakening | 1.07 | 2.53 | 0.13% |
| Mario Kart 7 | 2.40 | 5.32 | 0.12% |
| Metroid: Samus Returns | 1.34 | 3.77 | 0.10% |
| Monster Hunter 4 Ultimate | 4.17 | 6.24 | 0.07% |
| nintendogs + cats | 8.89 | 40.3 | 0.02% |
| Pokémon Alpha Sapphire | 1.44 | 2.87 | 0.51% |
| Pokémon Omega Ruby | 1.42 | 2.87 | 0.48% |
| Pokémon Ultra Moon | 1.02 | 1.97 | 1.96% |
| Pokémon Ultra Sun | 1.01 | 2.00 | 1.95% |
| Pokémon X | 2.47 | 3.32 | 8.11% |
| Pokémon Y | 2.41 | 3.34 | 8.11% |
| Super Smash Bros. | 2.81 | 5.07 | 0.26% |
| Xenoblade Chronicles 3D | 5.77 | 10.19 | 0.03% |
| Zelda: A Link Between Worlds | 2.19 | 4.39 | 0.16% |
| Zelda: Majora's Mask 3D | 1.35 | 2.59 | 0.05% |
| Zelda: Ocarina of Time 3D | 1.59 | 2.71 | 0.05% |
| Zelda: Tri Force Heroes | 2.22 | 3.54 | 0.09% |

Animal Crossing was there twice, in two file formats.

The Pokémon games load parts of their code as modules (CROs), which were not recognised in these
runs. Since then Pokémon X is at 0.06% and 1.55 s, and Ultra Sun at 0.14%.

Known problem: Pokémon X and Y show black patches on the hero's cheeks with the software renderer,
with every CPU.

### Sixteen more games

The same way, on the same PC. The time limit of `tools/checks/sweep.py`, 30 minutes for each step,
is too short for Kid Icarus: Uprising when another game is recompiled at the same time.

| Game | Recompiled | JIT | Interpreted |
| --- | --- | --- | --- |
| Cubic Ninja | 2.70 | 5.67 | 0.04% |
| Kid Icarus: Uprising | 1.77 | 4.34 | 0.09% |
| Kingdom Hearts 3D | 1.15 | 2.59 | 0.07% |
| Luigi's Mansion: Dark Moon | 11.94 | 13.71 | 1.47% |
| Mario & Luigi: Dream Team | 1.29 | 2.39 | 0.14% |
| Metal Gear Solid: Snake Eater 3D | 3.47 | 5.67 | 0.07% |
| Monster Hunter 3 Ultimate (1,200 refreshes) | 2.17 | 4.47 | 0.12% |
| Phoenix Wright: Dual Destinies | 7.58 | 40.3 | 0.12% |
| Professor Layton and the Azran Legacy | 1.10 | 2.32 | 0.20% |
| Resident Evil: Revelations | 3.81 | 6.49 | 0.20% |
| Spirit Camera | 2.14 | 3.10 | 0.17% |
| Star Fox 64 3D | 3.30 | 5.74 | 0.29% |
| Steel Diver | 1.04 | 2.14 | 0.02% |
| Super Mario Maker for Nintendo 3DS | 0.79 | 2.27 | 0.05% |
| Tomodachi Life | 0.76 | 1.81 | 0.07% |
| Yoshi's New Island | 2.17 | 4.17 | 0.11% |

Spirit Camera needs its paper book in front of the camera to go on after the tutorial.

### Ten games with Vulkan

These ran for 3,000 refreshes from their start, on the same PC with an RTX 4070 Ti, Vulkan at 3x, no effects,
three runs each on the fast cores, with 0.4.0 before its release. Work is the time of the processor for one
refresh, in milliseconds. Wait is the longest one. The first number is that of the JIT, the second that of the
recompiled code. None crashed, stayed black or stopped.

| Game | Work | Longest wait | Speed without a limit | Interpreted |
| --- | --- | --- | --- | --- |
| Donkey Kong Country Returns 3D | 2.68 / 1.88 | 80 / 64 ms | 376 / 513 % | 0.11% |
| Fire Emblem Fates: Birthright | 1.80 / 1.07 | 97 / 64 ms | 567 / 925 % | 0.18% |
| Kirby: Planet Robobot | 2.69 / 1.93 | 153 / 109 ms | 405 / 542 % | 0.24% |
| Kirby: Triple Deluxe | 2.23 / 1.52 | 97 / 66 ms | 504 / 741 % | 0.12% |
| Mario Party: Island Tour | 1.53 / 1.13 | 68 / 85 ms | 693 / 917 % | 0.11% |
| Minecraft (New 3DS) | 3.98 / 2.71 | 118 / 31 ms | 286 / 416 % | 0.07% |
| Monster Hunter Generations | 1.89 / 0.79 | 40 / 21 ms | 627 / 1313 % | 0.06% |
| New Super Mario Bros. 2 | 1.13 / 0.79 | 59 / 63 ms | 1025 / 1400 % | 0.07% |
| Paper Mario: Sticker Star | 1.95 / 1.16 | 88 / 49 ms | 112 / 119 % | 0.09% |
| Yo-kai Watch 3 | 1.31 / 0.78 | 46 / 20 ms | 832 / 1422 % | 0.13% |

Five of them showed exactly the same 3,000 pictures with both, and Triple Deluxe and Yo-kai Watch 3 all but two or
three. In New Super Mario Bros. 2 (367) and Donkey Kong Country Returns 3D (1,224) more were different, by 0.6 and
1.5 % of the dots where one was looked at, mostly sparkles. Each CPU gives the same pictures again in a second run, so
it is probably chance that depends on the time. Minecraft makes a random world.

### The application

- A game is recompiled from its page or its menu in the application list, with its installed update
  if it has one. The status bar tells what runs the game.
- Compressed games (`.zcci`, `.zcxi`) are recompiled as they are. Kirby: Triple Deluxe is 8.8 % smaller as a `.zcci`,
  shows the same 3,000 pictures at the same speed, and gives the same library except for the time in it.
- On processors with fast and slow cores, Windows keeps a program whose window is not in front on the slow ones.
  Recompiling then took about three times as long (i5-12600K, Windows 10). So the recompiler tells Windows not to do
  that to it and its compilers, and Fusion3DS does the same for itself while a game runs, which may be on a second
  screen (`src/common/fast_cores.cpp`). Kirby: Triple Deluxe takes 77 instead of 308 s from the list, with another
  window in front.
- When the recompiled code does not match, because an update was installed since, the game runs on
  the JIT until it is recompiled. The start notes that in `recompiled/TITLE_ID.refused`, and the page
  of the game says so until a start can use the code again. A mod of the player (`code.bin`, or a patch) that
  changes more than a quarter of the functions does the same. The page names the mod then, because
  recompiling again does not help: code is only made from the game and its update.
- On Android a game tells at its start and in its menu whether it runs as recompiled code. Its page also
  tells why the last recompile failed, as the notification with that may be turned off.
- Code that had to be interpreted is written down next to the library, and gets recompiled the next
  time.
- A Link Between Worlds ran at full speed to its title screen with OpenGL and Vulkan on an NVIDIA
  RTX 4070 Ti.
- A game can be stopped, restarted or changed at any moment. Before, all of Fusion3DS froze if the game had just
  finished loading, asked for a text or a Mii, opened a camera or took a picture with it: its thread waited for
  the window, and the window for the thread. 1200 quick starts and ends at random moments went through, with
  the home screen and without it. The program before froze 24 times in 65 starts.
- A game that ends by itself just as another one is started no longer takes the new one with it.
- With separate windows, the window of a game stays open while the game waits for a text or a Mii. Closing it
  then froze Fusion3DS.
- Record Movie works while a game runs: the game starts again, and the movie with it. Before, the message was
  "Movie recording cancelled.", and nothing was recorded.
- A movie that was recorded with the settings as they are at first was out of step with the game after about
  half a second of playing it, because files took as long as the computer needed. The settings "deterministic
  async operations" and "async file operations" change that, and with both the other way round a movie ended at
  the same picture on the PC. A game that records or plays a movie now runs as with these, whatever is set.
  Movies of 33 seconds were in step until the end: Mario Kart 7 with Vulkan and Metal Gear Solid 3D with OpenGL,
  both in their opening and menus. A movie of an older version can still go out of step.
  What waits for the network goes on as before, so an online game cannot be played back.
- Known limits of movies, as in Azahar: the game's save data has to be as it was when the recording began, and
  the windows for a movie say so now. The microphone, texts, Miis and the battery of a laptop are not in a movie.
- Known limit: Fusion3DS can still freeze if a game is stopped just as it asks for a file in place of the
  camera, as a played movie ends, or as the graphics debugger stops it. This was read in the code, not seen.

Not tested yet: long play, mods, and most games with OpenGL and Vulkan.

### A game changes over while it runs

When the recompile of the running game ends, `System::UseNewRecompiledCode` has its library opened and
compared with the game's code on a thread of its own, through a loader of its own. Between two slices the
emulation thread then makes new processors with the state of the old ones (`src/fusion/cpu/change_over.cpp`).
Nothing else changes, so the game does not stop and no save state is needed.

- A game that already runs on a library keeps it until its next start. So does one whose movie is recorded or
  played, as that needs one clock from start to end, and one in the debugger.
- A test changes a small game over in the middle: same results, and the change itself takes none of the
  console's time.

On computers, a new game can be recompiled while it is played (`src/citra_qt/auto_recompile.cpp`). The player is
asked once, before the first game that could be. It begins 10 seconds after the start, without a window; the
status bar shows how far it is. Beside a game one compiler runs for four threads of the processor, and
only one with up to eight threads (`FUSION3DS_COMPILERS_WHILE_PLAYING=1` to `9` to compare, 0 for all). It does
not begin on battery or with less than 4 GB free. A title that failed, was stopped, or whose code was deleted is
left to the player (`TITLE_ID.byhand`). One whose library does not fit any more, after an update, is made again.

Tried with 0.4.0 before its release, on the i5-12600K with Windows 10:

- New Super Mario Bros. 2 changed over on its map, with music, after a recompile of 280 seconds. The longest time without
  a new picture was 0.07 s, and the sound had no gap. The question came once and not again.
- With a change after half of the time, 1,800 pictures of Ultra Sun and A Link Between Worlds were the same as without. In
  Xenoblade 40 differ, but there the JIT and the recompiled code differ without a change, too, in how the grass sways.
- When Windows kept the compilers on the four slow cores of the processor, the game lost at most 3 % of its speed
  (Minecraft). At normal speed they stay at 98 to 100 % on all cores, too. Without a speed limit, with this many
  compilers beside them:

  | Compilers | New Super Mario Bros. 2, alone and beside | Recompile | Minecraft | Recompile |
  | --- | --- | --- | --- | --- |
  | 4 | 870 to 913, 801 to 834 % | 150 s | 285, 265 to 271 % | 184 s |
  | 6 | 516 to 529 % | 113 s | | |
  | 8 | 456 to 470 % | 93 s | | |
  | 15 | 732, 311 to 331 % (a longer stretch) | 83 s | 233, 148 to 168 % (a longer stretch) | 106 s |

  Four leave one of the six fast cores to the game, which probably is why. Only this processor was measured.
- A game that ends does not end its recompile. Closing the window asks, and leaves no compiler behind.

### The interpreter beside recompiled code

FastInterp also runs a block whenever the next recompiled one would cost more than what is left of the
slice, so it meets any code of a game sooner or later. A comparison with the JIT, instruction by
instruction, found 63 of 238 kinds with other results. About 25 were skipped (UMAAL, SMLAD and its
relatives, SMMUL, SSAT16, the ASX and SAX kinds, SWP, VMOV of half a double). VMOV between two registers and
two singles was taken for a store: one run of a game wrote 1,320 words to wild addresses. Others were wrong
at the edges: conversions of NaN and of numbers that do not fit, numbers close to zero, rounding modes,
vectors (FPSCR.LEN), `blx lr`, UHSUB8, and the time that Thumb and fused instructions take. Now both agree.
`src/tests/core/arm/fastinterp.cpp` compares them with random code: each instruction, and blocks with a
branch at the end. Not compared: the bits in FPSCR that record what went wrong in a calculation, which
FastInterp does not set, and LDRT, STRT and their relatives, which the JIT does not know. Floating point
instructions take about a third longer in FastInterp than before, others are as fast as they were.

### Floating point like the game asks

A game chooses how the processor rounds, and whether numbers close to zero become zero. Recompiled code
always rounded to the nearest. Counted over 3,000 frames of nine games on a PC: seven round to the nearest
nearly all the time, but Metal Gear Solid 3D rounds toward zero in 82 % and nintendogs + cats in 84 % of
their processor time. Now the host is in the game's mode while recompiled code runs
(`src/fusion/cpu/host_float.h`), and in ours while Fusion3DS's own code does. Games that were recompiled
before follow a change with the next slice, without being recompiled again. In Metal Gear Solid 3D a JIT ran
361,741 stretches of code (470 million instructions) again after the recompiled code and came to the same
registers and memory each time. With 0.2.0, 14,286 of 180,553 stretches differed, nearly all in the last
digit of a number.

A calculation without a result, such as infinity times zero, gives a NaN. An x86 processor makes a
negative one of it and an ARM11 a positive one, and Pokémon Ultra Sun looks at the sign. Whenever a result
is a NaN, recompiled code now makes it again by the ARM's rules (`vfp_nan_s` and `vfp_nan_d` in
`tools/recompiler/abi/recomp.h`). Numbers close to zero are left to the host's processor, which costs less.
Compilers like to move the sign of a product to the other side of the rounding, to leave out the way from a
single to a double and back, and to calculate with constants themselves, always rounded to the nearest. That
gives another last digit or another small number, so they are kept from seeing it (`VFP_HIDE`, `vfp_whole`).

### Recompiled code beside the JIT

`src/tests/fusion/recompiled_code.cpp` makes a "game" of random instructions, lets the recompiler build it
like any other, and runs each piece in both: each of the 238 kinds of instructions of `arm11_instructions.inc`
alone, 2,400 pieces of two to nine instructions, and 2,400 chains of calculations with real numbers on few
registers, some of them on a condition or with constants, with seven modes for calculations with real numbers
and also with too little time to finish. Registers, flags, memory and time have to be the same at the end. It
takes minutes, so it only runs when it is asked for:

    FUSION3DS_RECOMPILER=.../3dsrecomp tests "[.recompiled]"

What it found: the NaNs above, VCVTR of exactly 0.5, the processor's mode in MRS, and the value that a store
of pc, or of a base register that is not the lowest one, writes. Known and left: only the JIT collects in
FPSCR what went wrong in calculations, a calculation with pc as its destination never changes to Thumb code
(nor does it on an ARM11), and nothing but the JIT knows big endian memory.

A game that an older version recompiled goes on working, without these repairs. The recompiler writes the
generation of its code to `recompiled/TITLE_ID.made`, and the page of a game says "Recompile again for the
newest repairs" when that file is missing or older than `Generation` in `src/fusion/cpu/recomp_abi.h`.
`tools/checks/recompiler.py` compares that number with the recompiler's own.

### Recompiled code counts time like the JIT

Azahar's JIT counts what each instruction costs, and one tick for an instruction that its condition skips.
Recompiled code pays for a block of code at its start, but kept that also for the part behind a branch that
is taken. Metal Gear Solid 3D was charged 23 % more time than with the JIT for the same instructions, so the
game got less of the console's processor than it should. Now a block that is left early gives back what it
did not run. FastInterp took the full price for skipped instructions and takes one tick now. This is in the
recompiled code itself, so **a game that was recompiled with an older version has to be recompiled once** to
get it. It goes on working as it is.

### A game that changes after it was recompiled

A library knows the code that each of its functions was made from. A function that an update or a mod
changed hands its address back, and the interpreter runs it. The divisions of the C library have a second
entry, our own code that lets the computer divide (`natives.rs`), and up to 0.2.0 nothing checked that one:
it called the changed code, which handed back the address that led to it again, so the game stood still
with a black picture. This needed an update of the game that was installed after recompiling, changed less
than a quarter of its functions, and changed a division. Often the division has no function of its own, because
another one ends with a jump to it and has its code. Now such an entry belongs to all functions that have the
code at its address (`Library::Unit::FindNatives`), and while one of them is changed, all divisions are the
game's own.

When a mod with a patch meets a library that does not fit even without the patch, the page of the game says
to recompile it, and no longer that the mod is the reason (`ShouldRun`).

Counted on a PC over 600 to 1,200 refreshes: Luigi's Mansion: Dark Moon, recompiled with 0.2.0, sent only 723
draw calls per refresh in its first scene, and the JIT 885. Now both send 885, which costs 14 to 16 % more work
there. In the laboratory it needs as much as before.

Work of the processor for each refresh, recompiled with 0.2.0 and with 0.3.0, three to six runs without a limit
of speed (Core i5-12600K): Metal Gear Solid 3D 1.10 and 1.07 ms, A Link Between Worlds 1.15 and 1.12, Pokémon
Ultra Sun 1.30 and 1.28, Xenoblade Chronicles 3D 3.36 and 3.37. In five games, 2,936,462 pieces of recompiled code
ran beside the JIT. Two in Metal Gear Solid 3D left other values in registers that nothing reads after a division.

### Code that has no recompiled version

Plugins (3GX), and functions that a mod changes, have no recompiled code, so the interpreter runs them. When
that is much of the work, the JIT is faster for all of it. Each core counts what it runs
(`src/fusion/cpu/interpreted_share.h`): after three seconds of processor time in a row with more than 20 %, the
JIT takes over there until the game is started again or a save state is loaded. Games without mods are far below
that, see the tables at the top. The log says when it happens. The window then says "CPU: JIT", and on Android the
menu of a game says why. With "CPU JIT" switched off everything stays as it was.

Where the 20 % come from: each game was played without a picture for 3,000 refreshes on a PC (i5-12600K), two runs
of each kind. Seconds in the game's code, and the share that could be interpreted until the JIT is as fast, if a
second of it cost the same in small pieces:

| Game | Recompiled | JIT | Interpreter | As fast at |
| --- | --- | --- | --- | --- |
| Luigi's Mansion: Dark Moon | 5.34 | 6.52 | 26.55 | 6 % |
| Zelda: A Link Between Worlds | 0.94 | 2.42 | 5.75 | 31 % |
| Mario Kart 7 | 1.10 | 3.21 | 6.72 | 37 % |
| nintendogs + cats | 5.66 | 20.85 | 32.83 | 56 % |

Small pieces cost more than that. For a trial, a share of the recompiled functions was left out, as if a plugin
had changed them (one run of each, 6,000 refreshes). In A Link Between Worlds 10.2 % were interpreted then, and it
took 3.46 s, with 1.81 recompiled and 3.81 with the JIT. So it is as fast at about 12 % there. In short runs the JIT
also needs a larger part of its time to translate, which makes the last column too high.

One limit cannot be right for all of them. A lower one would come close to Pokémon X and Y, where 8 % are
interpreted without any mod, and would cost games like nintendogs + cats more than it saves in others.

With more left out, the JIT took over in both games that were tried, and nothing crashed: at 62 to 89 % interpreted
in Mario Kart 7, and at 68 to 94 % in A Link Between Worlds. Until it did, that took 0 to 1.8 s longer than the JIT
from the start. In A Link Between Worlds all pictures were the same as with the JIT. In Mario Kart 7 they differ in up
to 12 % of the dots even when all of it is recompiled, probably for the same reason as in the games above. No
real plugin was tried yet, and nothing of this was measured on an ARM processor.

If more than a quarter of a game's functions are changed when it starts, the recompiled code is not used at all, and
the JIT runs it from the beginning.

`src/tests/fusion/recompiled_code.cpp` runs a program next to the library of another game, so that all of it is
interpreted, and checks that it comes to the same results before and after, at the same cost of time on the
console's clock. The test takes 10 s in place of 15 when the JIT may take over.

### Loading modules

The Pokémon games of the 3DS load parts of themselves, such as a battle, as modules, and tell the
processor about each word that they change. For each call the interpreter looked through all of its
decoded code, 16,384 places, so a recompiled game stood still for up to half a second when a battle began
or ended. Now the first call for a page removes all decoded code that starts in it, and the others have
nothing left to do. On a PC the longest system call of Ultra Sun went from 429 to 12 ms, and that of Omega
Ruby from 102 to 17 ms. What is left builds something for the graphics card. Memory and pictures stayed the
same in six games. `src/tests/core/arm/fastinterp_cache.cpp` compares the cache with a
simple model over random changes.

## Moving over from Azahar

At the first start on Windows, Linux or Mac, a window shows what there is in the folder of Azahar,
Citra or Lime3DS, and copies what is ticked. File > **Bring over from Azahar...** opens it at any
time, also for the folder of a portable copy. `src/fusion/import` does the work, without Qt.

- It brings saves, extra data, Miis and other data of the console, play times, installed games,
  updates and DLC, texture packs, mods, picture filters, cheats, the settings of single games,
  controls, graphics, layout, sound, language and the folders with games.
- The other folder is only read. No setting of ours leads into it afterwards: a path that does is
  left out, also if it has another name there because of a link. A folder with games that is left out
  for this is named at the end. If Azahar was told to keep its saves elsewhere, they are read from
  there, and a drive that is missing is named.
- A save is copied as a whole or not at all. What we have stays, unless the player ticks a single
  game to use the other save. Then ours is kept beside it, as `data.before-` and the date. A save
  that has the same bytes in both is not offered.
- The save of a game and its extra data come or stay together, with one tick. If only our extra data
  is there, the tick is set.
- The name and settings of the console can be exchanged in the same way. They are ticked for
  somebody who has no save here yet, because the first start makes new ones.
- Everything is copied under a temporary name first. After a stop, a full drive or a crash, each
  save is the old or the complete new one. The next start puts an interrupted exchange in order and
  removes what was half copied. If the drive with that save is not there, it waits for it.
- Somebody new gets all settings of Azahar. For somebody who has changed a setting in Fusion3DS or has
  favorites, the boxes for controls and graphics are there, but not ticked. Folders with games are
  added to ours.
- Miis come over one by one if there are some here. Theirs go to free places, ours stay where they are, and a
  Mii that is in both does not come twice. A console has room for 100, so if some have to stay behind, the end
  says how many. The file from before is kept beside the new one, as `CFL_DB.dat.before-` and the date. Until
  0.2.0 no Mii came over, except into an empty folder, because each console has a file for them from its first
  start on. If the name and settings of the console here are kept, the Miis count as made on another console,
  and games such as Tomodachi Life can refuse those that may not be copied. The window says so.
- *Later*, Cancel or closing the window let the question come again at the next start, and so does a
  missing drive with saves. *No, Thanks* does not.

Stays behind: save states, which load only in the exact version that made them, shader caches,
screenshots, logs, dumps, the name and token for multiplayer, window positions, the design of the
window, and settings for logs, updates and debugging.

`src/tests/fusion/import_folder.cpp` tests it with made-up folders: a stop after each step, a
process that is killed, a full drive, files that cannot be read, links, other programs that write
meanwhile, and that the other folder has the same bytes and times afterwards. Built for Windows, the
same tests pass in Wine, with paths longer than 260 letters. Wine cannot make links, so those were
not tried there.

Known limits: a save of the console that both have, such as its list of friends, stays ours without
a question. Play Coins stay ours, too. If there are Miis on both sides, the player's own Mii from there is
an ordinary one here. Saves larger than 64 MB are not compared, so they are offered also if they are the same.
Our extra data stays beside the save from Azahar if Azahar has none for that game. Whether Azahar is
running is known only on this computer and by the name of its program. Azahar's Flatpak is found
only if Fusion3DS may read `~/.var/app`. An encrypted game stays encrypted. Not tested on a Mac yet.

On a Windows PC a copy of a folder that Azahar had really used (6.9 GB, 32,472 files) came over in 131
seconds without a problem. All nine saves were the same, two games went on from theirs, and the folder it
came from had not changed.

## Miis

- The Standard Mii may be copied now, as the one of a console. Tomodachi Life refused it as a look-alike of
  somebody else's Mii.
- The Mii with the name Fusion, which is there so that Super Mario Maker starts, belongs to the console it is
  on now. In a folder that has one already it stays as it is, since games may know it.
- When a game asks for a Mii, the page shows all of them with their faces, and marks the one that the game
  means. It was the one before, also on Android. If the game means none, that is the first one. On a PC the
  program could end there. Miis that the game does not take are pale. Mouse, keyboard and controller work.
- `src/tests/fusion/mii_file.cpp` tests all of this with made-up files.

### Our own faces

Games put the heads of Miis together from the parts in `CFL_Res.dat`, a file of the console. Without it,
every Mii had a "no entry" sign for a face, here and in Azahar. Now Fusion3DS brings parts of its own: heads,
hair, eyes, brows, noses, mouths, beards, glasses, wrinkles and make-up, in all numbers that a console knows, so
that a Mii keeps its look. How they were drawn, and why nothing in them comes from Nintendo's file:
[tools/mii](../tools/mii/README.md).

A game gets the first of these that is there:

1. the system title 0004009B00010202, if it is installed
2. `sysdata/CFL_Res.dat`, the player's own file, chosen with *File > Mii Faces* (Android: *System Files*)
3. our own parts, which are in the program

Tried on 2026-12-29:

| | |
|---|---|
| Mario Kart 7 | Linux: the page to choose a Mii, the driver on the kart and the small picture, with more than 20 different Miis, also after changing the Mii. Android (BlueStacks, Vulkan): the same with two Miis, also when the screen turned or the app was in the background meanwhile |
| Tomodachi Life | The page for the looks of a Mii, 12 different Miis |
| Super Mario Maker | Starts and goes on |
| A dumped Mii Maker | Shows the Miis in the room, also with closed eyes and an open mouth. Saves new ones where games find them |
| A `CFL_Res.dat` from a console | Taken over by the page *Mii Faces*, shown by Mario Kart 7. A file that is cut off is refused |

All parts were looked at beside those of a console, as our own pages draw them. Not tried: Windows, a Mac, a
phone, other games with Miis, and a scene of a game in which Miis change their expression often.

On 2026-12-30, on top of 0.3.0, Mario Kart 7 on Linux was tried again with five Miis: the page, the driver and
the small picture are right. The table is from the state before.

Limits:

- Mario Kart 7 shows no heads at all with a file of 2.6 MB. With 1,083,400 bytes, the size on a console, it does,
  so ours is no larger. Hairstyles are a little simpler for that, and some have fewer curls or points.
- A look-alike is not the original: small things such as the bend of a lock of hair are different.
- The pages show a Mii with our own small renderer (`src/fusion/mii/picture.cpp`), not with that of a game. Light and
  shine differ a bit from game to game.
- There is no way to make or change a Mii yet. A dumped Mii Maker works, and saves into the same place.

## Setting up system files from a console

File > Set Up System Files needs the keys of the player's own console, and the keys that tell whether a system
file is really from Nintendo. Fusion3DS comes with neither, and does not take the second kind from a keys file.
So this **cannot work in this version**, and could not in 0.2.0. `docs/system-files.md` says so.

- Until 0.2.0 it removed the system files first and then failed. Now it looks for all keys first. If something
  is missing, it says what, and nothing changes. The Android app does the same, and its page for this says so
  before anything is typed. Until 0.2.0 that page promised that it works, in 14 languages.
- With all keys, everything is taken over from the console before anything changes. If a step fails, the files,
  the number of the console and its network address are as before. The old system titles go last.
- When the program on the console was closed, Fusion3DS waited forever, also with a game that it played from a
  console. On Linux it could also end. Now it says after about ten seconds that the connection is gone.
- A keys file with the line ends of Windows is read now. It counted as empty before.
- `src/tests/fusion/console_setup.cpp` tests this with a stand-in for the console and made-up keys: a console
  that stops answering at each step, one from another region, data that is not valid, and a file that cannot be
  written. A real console was not tried.
- Known limit: once the new system files are being loaded from Nintendo's servers, the old ones are gone. If
  that breaks off, the setup has to be done again.
- Known limit: system files that Azahar has loaded with the data of a console are encrypted for that console.
  They come over, but do not work here without the OTP of the console, see below.

### The OTP of a console

Up to 0.3.0, every OTP ended in "Missing Crypto Keys" (GitHub issue 5), as Azahar opens it with a key that it
has built in. Fusion3DS does not ship that key. Now there are two ways without it:

- An OTP that is not encrypted (`otp_dec.mem` of GodMode9) is taken as it is.
- For an encrypted one, the key comes from the player's own `sysdata/boot9.bin`, the way Lime3DS took its keys.
  Only that one key is read from it. The settings ask for the file when it is needed.
- Nintendo's signature on the certificate of the console cannot be checked without `rootPublicXY`. Then the
  status is "Cannot Validate Signature", as for the other three files. The hash in the OTP is always checked.
  The setup above still wants the signature.
- Tested with a made-up OTP and boot ROM only. Neither files of a real console nor the HOME Menu were tried.

## The home screen

`src/fusion/launcher` is what the program shows when no game runs: a grid of tiles with the icons of
the games, a page for each game with its Launch button, and a page to choose a theme. `HomeScreen` is
one Qt widget that paints everything itself, so a theme can change all of it. `game_list_home.cpp`
in `src/citra_qt` connects it to the game list of Azahar, which is still there under View > Home
Screen.

- The grid has 1 to 8 rows. Mouse and keyboard can do everything. A controller can choose and start
  games, move tiles, use folders, menus, questions and the settings, change the theme and the volumes.
  File dialogs and typing need a mouse or keyboard.
- A tile that is held can be dragged to another place, into a folder, or onto another game to make a
  folder of both. *Move* in the menu of a tile does the same with keys or a controller. `Arrangement`
  keeps the order and the folders and writes them to `home_screen.json` in the configuration folder
  after each change. A game is known by its path, or by its program ID if the file has moved, and
  keeps its place while its file is missing. `src/tests/fusion/launcher_arrangement.cpp` tests this.
- Settings, questions, messages and all other dialogs open inside the window (`popups.h`): `Sheet`
  takes the dialog, puts it on a card in front of a blurred picture of what was there, and gives it
  back. The dialogs of Azahar know nothing about it. While a game runs, the sheet is a window without
  a frame exactly on top of the main window, because nothing can be painted on the game's picture.
  Only file dialogs, the chat of a multiplayer room during a game and the windows for developers are
  windows of their own.
- `Style` draws buttons, switches, lists, menus and all other controls in the colors of the theme.
  `LookOf` takes these from the theme and makes sure that all texts can be read.
- 16 themes come with it: ten colors and six styles. Their pictures are made by the programs in
  `tools/launcher-art`, their music and sounds by `synth.cpp` when they are chosen.
- Themes of the 3DS HOME Menu are read by `theme_file.cpp` and `wave_file.cpp`: background, tiles,
  colors, sounds and music. The background is the picture of the top screen, which is larger than the
  one of the bottom screen. They can be decrypted `.cia`, `.cci`, `.3ds`, `.cxi` or `.app` files, `.zip`
  files, or folders with a `body_LZ.bin`. All of 27 dumped themes load and look right.
- `src/tests/fusion/launcher_files.cpp` tests the readers with made-up files. Damaged files by the
  hundred thousand did not bring them down. `launcher_arrangement.cpp` tests the order and folders.
- `fusion_launcher_preview` (`-DENABLE_LAUNCHER_PREVIEW=ON`) draws the pages with made-up games into
  picture files.

On a Windows PC (i5-12600K, RTX 4070 Ti) it reads 39 games in 1.6 s and draws about 140 pictures a
second while the grid scrolls, with one core busy in a window of 1706x960 and up to 1.9 cores
at 2560x1377. Known small faults: a gap of about 0.1 s when the grid is scrolled in the first two
seconds after maximizing, and up to 2 s until the program has ended when it is closed right after its
start.

Not tested yet: a game controller (only a virtual one), a real encrypted theme (it has to be refused
with a message that says so), a dump of the console's own theme data (`BodyCache.bin`), and themes
with several background pictures from other sources than these 27.

### What a player has been shown

0.2.0 showed neither first steps nor news, but it wrote down what a player had seen, because that cannot
be found out later. From 0.3 on, `src/fusion/news` also decides what opens by itself when the program
starts without a game (`AtStart`), and what is remembered once it was closed (`Shown`). Never both open.

On the computer one thing opens after the other: the message that the folder for saves is not there, the
window about Azahar, and then the first steps or the page "What's new", or neither. If a game was named on the
command line or opened from the Finder, neither of those two opens, and they come at the next start without
one. If the whole program is closed while one of them is open, it counts as not seen. Both are also in the
menu Help, "First steps..." and "What's new...", and off while a game runs. The offer of a new version
waits until nothing else is open and no game runs, and asks again every second whether that is so. What it
does is under "Updates".

The page (`src/citra_qt/whats_new.*`) has a card for each thing that is new, newest version first. "Show me"
and the other buttons open the settings, the window about Azahar or the first steps over it, and afterwards
the page is there again. "All changes" opens the list of versions in the browser.

| Player at the first start of 0.3.0 | `setup_seen`, `news_seen` | What opens | Afterwards |
| --- | --- | --- | --- |
| New, also with settings from Azahar | nothing stored | The first steps | true, 0.3 |
| New with 0.2.0 | false, 0.2 | The news of 0.3, which offer the first steps | true, 0.3 |
| Began with a beta, then 0.2.0 | true, 0.1 | The news of 0.3 and 0.2 | true, 0.3 |
| Began with a beta, without 0.2.0 | nothing, but the setting of the home screen | The news of 0.3 and 0.2 | true, 0.3 |
| Back from a later version | true, 0.4 | Nothing | true, 0.4 |
| Damaged value | true, 0.x | The news of 0.3 and 0.2 | true, 0.3 |
| 0.3.1 after 0.3.0 | true, 0.3 | Nothing | true, 0.3 |

- Both are in the section `UI` of `qt-config.ini`. A player from a beta is known by the setting of the home
  screen, which every beta wrote and Azahar never does. Whoever brings settings over from Azahar must
  not add that key.
- A value that is missing or damaged is decided anew, so nobody gets the first steps twice for it. A value
  from a newer version stays. `src/tests/fusion/news.cpp` has 16 cases with what opens for each.
- Looking at the page from the menu changes nothing in the settings, unless it was due anyway. Somebody new
  who does so before the first steps have opened still gets those.
- `Start:` in the log says what opened: `first steps`, `news` or `nothing to show`. There is no such line if
  a game was started or the program was closed before.
- `fusion_start_preview` (`-DENABLE_LAUNCHER_PREVIEW=ON`, source in `tools/start-preview`) starts the program
  as each of the players in the table and some more, 59 starts in all. It checks what opens, what is stored
  then, every button of the page at three sizes, that a controller gets to everything, and the page for
  updates with a made-up GitHub. With `--pictures`, it saves the page in every theme.
- Not tried yet: a real Mac, where the game to start with is named only after the program is there, and a real
  controller.
- On Android `NewsSeen` is beside `FirstApplicationLaunch`, which has the part of `setup_seen`.
- On Android `NewsSeen` is beside `FirstApplicationLaunch`, which has the part of `setup_seen`. The page is
  built there, see "What's New and the choice of the picture" under Android.
- The texts for the computer and for Android are in `dist/whats_new`, one file for each release.
  `tools/whats_new.py` makes `src/fusion/news/entries.cpp`, `whats_new.xml` and `WhatsNewEntries.kt` from
  them, which are in the repository, so no build needs Python for it. The texts are in English in every
  language for now.
- An entry with `needs` is about something that is not finished. It is left out, and
  `tools/checks/whats_new.py --release` lets no download for computers be packed while there is one, or
  while the release has no file of its own. Nothing asks for it when the Android app is built.

### The first steps

`src/fusion/launcher/guide.*` is a window with four short pages: the folder with the games, Original or
Enhanced, the controller, and what to press while playing. It gets everything about the program from a
`Host`, which `GMainWindow::ShowFirstSteps` in `src/citra_qt/first_steps.cpp` fills. With one page alone,
as for the button on the page "What's new", it has no steps and only a button to close it.

- Each page can be skipped, and what was done on it counts at once. "Skip All" ends all of it. The arrow
  above, Escape and B on a controller go one page back, and close it on the first.
- The page about the folder is left out at the first start if there is one already, because it came over
  from Azahar.
- The cards show `dist/choice/original.jpg` and `enhanced.jpg`, the same scene of our own drawn with each
  choice. Original and Enhanced change the six settings of `Presets` and hardware anti-aliasing. As long
  as the pages are open, "Original" and "Keep My Settings" bring anti-aliasing back as it was. "Keep My
  Settings" is only there for somebody whose settings are neither of the two.
- One press of the right one of the four round buttons sets up a whole controller. It becomes A, as on the
  console, whatever is written on it. The games then listen to every known controller, also to one that is
  plugged in later, and no longer to the keyboard. "Use the Keyboard Instead" brings the keys back. A stick
  set up here or with the button in the settings gets a dead zone of 10 %.
- A controller that SDL does not know cannot be set up here. The page says so.
- Without the home screen, a controller can set itself up on that page, but it cannot press the buttons of
  the window.
- `fusion_guide_preview` (`-DENABLE_LAUNCHER_PREVIEW=ON`) draws all pages in all states with made-up
  computers behind them, and goes through them with a controller that it plugs in itself. With `--case` it
  goes through the real program. `src/tests/fusion/controller_setup.cpp` has the controller alone.

Not tested yet: a controller that is not a virtual one, and a Mac.

### Original and Enhanced

`src/fusion/presets/presets.*` has two sets of picture settings for the computer. The first steps offer them,
and so do two buttons at the top of Settings > Graphics > Enhancements. The buttons only change what is
selected below them, so nothing is kept before "OK", and each setting can still be changed on its own.
Neither is there for a single game, and Enhanced is off with the Software renderer.

Original is what a new player has: 1x, and Smooth Motion, Smooth Models, Ambient Occlusion, Rim Light and
Sun Shadows off. Enhanced turns the five on, the last three with Normal, and raises the resolution to what
fits the screen: 2x at least and, by the kind of graphics card, 6x at most. It never lowers the resolution
that is set, "Auto" stays, and hardware anti-aliasing goes off, because the light and shadow effects do not
work with it, which the page then says. A game with settings of its own keeps them. The limits of the
resolution are guesses. Only an RTX 4070 Ti was measured, at 3x and 4x.

The kind of card comes from Vulkan, also with OpenGL, whose name for the card is looked for among those that
Vulkan lists (`CardOf`). If it is not there, the limit is 3x. The log has a line with the result, such as
`Enhanced: 4x for 2560x1440 on "NVIDIA GeForce RTX 4070 Ti"`.

`slow_game.*` beside it finds out that a game stays slow, for the computer and Android alike. It takes the
sums of ten seconds that the log has as "Speed". Three in a row below 90 % of the speed limit are a slow
game, after a first minute that does not count. The time that a game waits for graphics pipelines is taken
off, but only Vulkan can tell it. With a limit above 100 %, a game that reaches 90 % of normal speed is not
slow. It cannot tell whether the effects are to blame.

On the computer, a player who chose Enhanced is asked then ("This game runs slowly"): `watch_speed` in
`qt-config.ini`. "Make Them Lighter" is offered while the light and shadow effects are on and not lighter yet (see
below). "Turn Off for This Game" writes the five effects as off into the settings of that game, and
the resolution stays. "Keep Them" means that nobody asks again until Enhanced is chosen once more. A program
without an ID has no settings of its own, so the effects are back at its next start. A controller can answer,
but not without the home screen. `WatchSpeed` in `first_steps.cpp` leaves out all time in which something
else can make the game slow or fast: a pause, a loading screen, fast forward, an open window, another
program in front, a recompile, an installation, a video, a movie, a room with other players, an Artic Base
server, and a screen with less than 59 pictures a second.

## Pictures between the game's pictures

`src/fusion/gfx/scene.*` records what the GPU is told to draw for each picture on the top screen. It
finds each object of a picture in the one before it, and draws the picture again with every object
part of the way between its two places. It knows nothing about single games: objects are told apart by
their shader, vertices, textures and values. Particles that a game draws many at a time from a list
in the uniforms are each followed on their own.

Things of the same shape, like the pieces of a floor, are told apart by the values that differ among
them. One where all of those are as before stands still in the world, and only the camera moved. One
that has just come into the picture is moved with the camera like the others. Before, pieces were
sometimes taken for the one beside them, and the floor had gaps for single pictures (Metroid: Samus
Returns). Draws that are only alike, with their textures and vertices at other addresses, are not taken
for the same thing when they mix their colors in different ways, or a new filter over the picture gets
half the colors of another one (Kid Icarus: Uprising).

Vertices that a game changes itself, and the colors it draws with, move part of the way too. Before
that, `src/fusion/gfx/motion.*` runs the game's vertex shader for some triangles of each object, with
the values of both pictures. An object that jumps, or shows another part of its texture like a letter
that changes, is drawn where it is in the newer picture. When most objects jump, the game shows
another place, and nothing is made.

`fusion_headless --between <refresh>[,<refresh>...]` checks this. It leaves out the middle one of
three pictures, makes it from the other two, and reports the mean difference to the game's own.
277 of 348 moving pictures from 20 game files come closer to the game's own than either neighbour
does. It was 257 before vertices, colors and jumps were looked at. In A Link Between Worlds, what is
left are letters that appear between two pictures, menus that start to slide, and Link walking.

In the application this is **Smooth Motion** (Emulation > Configure > Graphics > Enhancements, off by
default, OpenGL and Vulkan). When a game makes a picture every second refresh or less often, the
refreshes between show made pictures. The game's own picture then shows at most one refresh later.
Ocarina of Time 3D, Majora's Mask 3D and Omega Ruby go from 30 to about 60 pictures a second on
Windows with both. Films stay as they are, and so does a frame that builds on the picture before it,
like a motion blur.

It draws the scene three to five times for each picture of the game, so it needs a computer that has the
time. In 0.2.0 it went on with that when a game was far too slow already. Now it looks at each 60 refreshes:
after three times in a row that were more than 5% too long it rests, the recording too, and tries again
after half a minute, then after one, two and four. A single long refresh or a pause does not count. With the
test scene on a software renderer the speed was 42% with it, and 81 to 99% once it rested. A game that shows
a picture on each refresh has no use for it, and is only looked at now and then, so pictures between can
begin up to two seconds late when a game changes from 60 pictures to 30. In BlueStacks, Ocarina of Time 3D
had 60 new pictures a second for two and a half minutes at full speed, and it did not rest. With OpenGL,
where BlueStacks is far too slow, it rested. The rests are counted in refreshes, so at 5% speed it takes a
minute until the first one. Not tried yet: a phone.

What it costs on a PC with a Core i5-12600K and an RTX 4070 Ti, on Vulkan at 3x without a speed limit, in
milliseconds for each refresh (16.7 is full speed), the middle of five runs, before and after it learned to rest:

| | A battle in Xenoblade Chronicles 3D | Ocarina of Time 3D | Metal Gear Solid 3D |
|---|---|---|---|
| No effects | 6.9, 6.7 | 1.3, 1.3 | 1.8, 1.7 |
| Smooth Motion alone | 33.3, 11.4 | 3.6, 3.5 | 3.9, 3.9 |
| Smooth Models alone | 8.9, 8.7 | 1.8, 1.8 | 3.3, 3.2 |
| Enhanced | 41.8, 12.7 | 7.3, 7.2 | 6.4, 6.4 |

In that battle it rests after 300 refreshes. Until then a refresh takes as long as before. Without effects 12 of
12 pictures of these games stayed the same.

## Widescreen

**Widescreen** (Emulation > Configure > Graphics > Enhancements, off by default, OpenGL and Vulkan) makes the top
screen 16:9 or 21:9 and shows more of a 3D scene at its sides. `src/fusion/gfx/widescreen.*` runs the
game's vertex shader for some vertices of each draw to tell what it is:

- Things with depth are drawn narrower by as much as the picture is stretched. They keep their
  shape, and what was outside the picture comes into it.
- Flat things over a scene, like menus, are drawn narrower too, around the middle. They are cut off
  where the 3DS's picture ends, so that labels that wait outside it to slide in stay unseen.
- Flat things as wide as the picture, like a fade, stay as wide. So do things with depth that are a
  plate of exactly its size. Kingdom Hearts 3D clears its picture with one.
- A game that shows only flat things is stretched.
- Some games, like Bravely Default, draw the scene into a texture of another size and then fill the
  picture with it. Such a texture is treated like the picture.

It was compared in scenes of 15 games, among them both Zelda remakes, Mario Kart 7, Omega Ruby,
Smash and Bravely Default. Where a game's own model or backdrop ends, the sides show it: rooms end in
black in Ocarina of Time 3D, and at 21:9 the menus of Smash and the title screen of Metroid have black
bars. Some games may leave out objects that they expect to be outside the picture.

## Ambient occlusion

Enhancements > **Ambient Occlusion** (Off, Normal, Strong; `src/fusion/gfx/occlusion.*`,
`host_shaders/ambient_occlusion.frag`) adds soft shade in corners and where things touch.

- One pass reads the scene's depth and a copy of its colours, and writes darker ones, on OpenGL and
  Vulkan.
- **The camera** is measured, not guessed: the game's own vertex shader runs for one vertex, and again
  with the vertex moved a little along each axis. That gives the depth range and the angle of view. The
  depth range tells which draws belong to the scene. Stretched models give a wrong angle, so the one
  that most vertices agree on is used.
- **When:** before the first smoke, light or water, once the scene has as much that is solid as in the
  picture before. Otherwise before the first draw that ignores depth or has another camera, once it has
  at least 85% of its vertices. Otherwise when the picture is copied, used as a texture or cleared.
  Menus and logos drawn afterwards are not shaded. When much of the scene has left the picture at
  once, the menus tell that it is complete: they begin with the same draw as in the picture before. If
  they do not, or other menus were drawn already, that one picture is left as it is. This can happen at a
  cut.
- Each viewport is a scene of its own, as some games put the pictures for both eyes in one buffer.
- Pokemon games draw the scene a second time to find the outlines in it. That helper picture is left
  as it is, or the shade would become outlines.
- The shade fades with the game's fog, and there is none on what is white from light.
- It has no effect with hardware anti-aliasing.
- Slight bends, of up to about 20 degrees, get no shade. Round skies are made of flat pieces, and
  their bends showed as dark lines (Kid Icarus: Uprising, Mario & Luigi: Dream Team).
- Very far away, two values of the depth buffer are farther apart than two pixels, and the way to the
  next pixel says nothing about the surface. There a pixel some pixels away is taken instead, and the
  shade fades out where the depth is coarser still. Before, skies and seas got dots or dark bands
  (Majora's Mask 3D, Xenoblade Chronicles 3D). For the same reason the depth range is measured with a
  vertex that moves about as far as it is away.
- OpenGL gives the shader a depth with one bit less than Vulkan does, so two values are twice as far
  apart there. Before that was known, the sky of Majora's Mask 3D got lines on OpenGL only.
- Known: the edges of a sky box that writes depth can get a line (the sky in the opening of Alpha
  Sapphire, and in Maple Treeway of Mario Kart 7). They look like the corners of a room, and distance
  does not tell them apart: in Mario Kart 7 a part of the landscape is farther away than the box.
- Checked in 19 games on Vulkan and 14 of them on OpenGL, standing still and in motion, with stereo
  3D, both widescreen settings, Smooth Motion and the Overlay layout.

## Rim light

Enhancements > **Rim Light** (Off, Normal, Strong) adds a soft bright edge to what stands in front of
other things. It is drawn in the same pass as ambient occlusion, at the same moment and with the same
camera, and either one can be on alone.

- A pixel gets light by how much of what is around it (1.2% of the picture's height) lies far behind
  it. The surface that the pixel is on is continued to there first, so that floors get no edge.
- Ground that is seen from its side gets no light, or a flat horizon would become a bright line.
- Each place is looked at together with the one opposite to it. Leaves, ropes and other thin things
  have edges at both sides, and get little light.
- The light comes from above. It fades with the game's fog, as the shade does, and where a game has
  faded its picture to black.
- It costs about 1 ms per frame on Vulkan and 0.2 ms on OpenGL, at 4x on a GeForce RTX 4070 Ti.
- Checked in 19 games on Vulkan and 7 of them on OpenGL, standing still and in motion, with stereo
  3D, both widescreen settings, Smooth Motion and the Overlay layout.
- Known limits: a game's own glow can grow a little around lit edges (Monster Hunter 4 Ultimate).
  Far ridges without fog are lit like near things, which can look strong (Metal Gear Solid: Snake
  Eater 3D).

## Sun shadows

Enhancements > **Sun Shadows** (Off, Normal, Strong; `src/fusion/gfx/sun.*`,
`host_shaders/sun_shadows.frag`) lets things throw shadows on the ground and on each other.

- **Drawing:** what a scene draws is kept until the scene is complete. Then all of it is drawn once more
  in one go, into a shadow map of 2048x2048 as the sun sees it. The vertex shader's result gives the
  place in front of the camera, so this works with the game's own shaders. A pass before ambient
  occlusion then makes darker what the sun does not see. Things with holes in their texture, such as
  leaves, throw shadows with holes.
- **The camera's place:** games do not tell it. The vertex shader is run for one vertex of each draw and
  with it moved along each axis, which tells how the thing stands in front of the camera. What stands
  still in the world moves all in the same way, so the way that most things agree on is the camera's.
  Where the things stood is remembered, also for up to four places at once, so the sun keeps its place
  while the camera turns, at cuts, and when a game draws several scenes in a picture. Among many equal
  things more than one camera fits; the one that is most like the last one is taken then.
- **Up** is the axis that most of the large models have in common and that can point upwards in the
  picture: mostly y, and z in Luigi's Mansion. The sun stands behind the camera's first place, to the
  left.
- **How far:** the map covers what most of the picture shows, and changes its size seldom. A shadow
  reaches a fifth of that way and fades out before, or ceilings, clouds and the sky would darken all that
  is below them. So high things throw only a part of their shadow.
- **Figures** near the camera throw more of it: when round things are at least half in the picture, a
  shadow of round things reaches far enough for the tallest of them, up to 0.6 of that way. Those larger
  than 0.6 of it are taken for landscape and do not count. Before, a puppy in nintendogs + cats lost its
  shadow whenever another one at the edge of the picture changed that way.
- Only the sides that the game draws throw shadows. What the game does not draw, because the camera does
  not see it, throws none.
- What is turned away from the sun gets no shadow, as the game has made it darker already.
- Round things are made of flat pieces, and their shadows on themselves would show them: noses and hair
  put grey patches on faces (Ocarina of Time 3D). So round things have a shadow map of their own, beside
  that of walls, floors and boxes. Their shadows begin only at 2 % of the distance to the camera, and only
  where a surface faces the sun more directly. On the ground they still start at the feet. A thing is round
  when the angle between triangles that follow each other is between 7 and 70 degrees for at least 45 % of
  them, measured once for each model.
- How much a surface faces the sun decides how strong a shadow is, and it changes at the border of each flat
  piece. On faces that showed as dark triangles (Ursula in Kingdom Hearts 3D). So it is evened out over eight
  places around, 4 to 8 % of the distance to the camera away, unless they belong to something that rises from
  the surface. A shadow can only get lighter by that. In 13 scenes of ten games on a PC no picture got darker,
  and shadows on the ground stayed. It costs up to 0.14 ms for each refresh at ten times the resolution. A
  little is left: a soft wedge below Ursula's hair, and faint triangles on the left arm of the boy in Ultra Sun.
- Games move the depth of decals a little nearer. The depth is read as that of the things that are moved
  the least, mostly the ground, or the ground would be in its own shadow.
- There are no shadows in scenes with only one thing in them, when the camera cannot be found, with
  hardware anti-aliasing, without hardware shaders, and in 2D games.
- Checked with save states of 35 games on Vulkan, and 15 of them on OpenGL.

**The sliders** say where the sun stands and how dark the shadows are: Direction (Automatic, or 1 to 360
degrees), Height (40 degrees lower to 30 higher) and Darkness (50 to 150 % of what Normal or Strong gives).

- On a computer they are in View > **Sun shadows...** (`src/citra_qt/sun_window.*`), a window beside the
  running game that also has the choice of Off, Normal and Strong. The game shows each change at once. The
  sun is kept for this game or for all, and Cancel or Escape brings the old one back. In the settings of a
  game, "Use global configuration" for Sun Shadows takes the game's own sliders away too.
- On Android they are three rows below Sun Shadows, for all games or for one. They cannot be moved while Sun
  Shadows is off.
- **Automatic** is the sun as it was before there were sliders, to the last bit: behind the camera's first
  place, to the left, 55 degrees high. So it can stand elsewhere when the player comes back to a place from
  another side.
- **Any other direction** belongs to the place. Most of a place is built in one direction: its ground, its walls
  and its roads. The x axis that most of what stands there has in common is where the degrees begin, and from
  there they go clockwise. The largest things count the most. What moves counts little, and so does a sky around
  the camera, which may turn slowly. The sun is moved only when another axis is clearly better, three times once
  the place has been seen for 30 pictures.
- Tried in made-up places that somebody enters 192 times, each time from elsewhere and with another turn of the
  camera, with and without a sky that turns. With one ground, a floor of 64 tiles, a town that stands at an angle
  or an island, the same number gave the same sun in at least 190 of them. In a room or a valley that was so in at
  least 179. With Automatic it is another sun more than four times out of five.
- Where nothing has a direction in common, there is no such axis: with a floor of tiles that are turned at
  random, or with nothing but people and trees, up to three of four times the sun is another one than most of the
  time. In a corridor of which half is turned around, it is three to five of ten, depending on the way through it.
- In a place with 6000 things, finding the camera and the sun takes 1.2 ms for each picture on a processor with
  2.1 GHz, with a direction as without one.
- A sun that is lower than usual reaches the ground at a flat angle, and the shadows of round things would be
  gone there. So on level ground they begin at a flatter angle, as much as the sun is lower.
- The height stays between 15 and 85 degrees. With a low sun, more of what is high and far away stands in
  front of it. As the shadows of such things end before they get to the ground, some smaller things behind them have
  none either. In the test scene this shows from about 35 degrees below the usual height.
- `tests` compares the sun without the sliders with numbers from 0.2.0, and goes into five kinds of places from
  many sides. `tests "[.driver]"` moves the sun of the test scene while it runs and looks at where the shadows
  are, with Vulkan, OpenGL and OpenGL ES. `fusion_look_preview --only sun` goes through the window.

Known limits of the sliders: they were tried with one commercial game, Pokémon Ultra Sun, on a PC with an RTX 4070
Ti, where all three move the shadows at once, and not on a phone. No game tells where its own sun is, so the player has
to match it by eye, and a direction for all games means another side in each place.
The window needs a mouse or a keyboard, because the controller belongs to the game.

## Lighter effects

Enhancements > **Lighter Effects** (`lighter_effects`) is for graphics chips that are not fast. It changes three
effects, by shaders that are made a second time with `LIGHTER`:

- Ambient Occlusion looks at half as many places for each pixel: 12 to 32 in place of 24 to 64.
- Rim Light looks at 6 pairs of places in place of 12.
- Sun Shadows has a map of 1024 x 1024 in place of 2048 x 2048 for each of its two halves, and reads it 4 times
  in place of 9. As its pixels are twice as large, the edges of shadows are about as soft as before.

It is off on computers and on in the Android app, where it can be switched off. Enhanced does not change it. A
game profile leaves it out, as it belongs to the device and not to the game.

`tests "[.driver]"` draws the test scene with the full and the lighter effects and compares them: the effects
change 33 % of its pixels, and the lighter ones differ from the full ones visibly in 9 % of them, mostly as fine
grain. The picture is as dark on the whole.

`tests "What the effects cost"` measures them. In the test scene, on a processor with four cores and Mesa's software
renderers, so only as a comparison of full and lighter, in milliseconds for each refresh:

| | Vulkan 2x | Vulkan 4x | OpenGL 2x | OpenGL 4x |
|---|---|---|---|---|
| Ambient Occlusion | 28 / 21 | 51 / 30 | 23 / 13 | 47 / 27 |
| Rim Light | 13 / 7 | 32 / 13 | 11 / 5 | 30 / 14 |
| Sun Shadows | 22 / 16 | 32 / 15 | 15 / 9 | 31 / 21 |
| All three | 59 / 44 | 107 / 58 | 43 / 23 | 98 / 48 |

On Intel UHD Graphics 770 (Windows 10, Vulkan, 0.4.0 before its release, no speed limit), full speed being 100 %:

| Game | Resolution | No effects | All three | All three, lighter |
|---|---|---|---|---|
| Mario Kart 7, race | 2x | 599 % | 70 % | 119 % |
| | 3x | 266 % | 44 % | 74 % |
| Xenoblade Chronicles 3D | 2x | 178 % | 82 % | 105 % |
| | 3x | 129 % | 56 % | 70 % |
| A Link Between Worlds, outside | 2x | 325 % | 79 % | 123 % |
| | 3x | 210 % | 44 % | 69 % |

So all three need Lighter Effects and 2x there, and 3x is too much. In the test scene at 2x, Sun Shadows saved almost
nothing (2.47 and 2.43 ms), Ambient Occlusion 44 % and Rim Light 31 %. On an RTX 4070 Ti the lighter ones make no
difference beyond that between two runs. OpenGL was not measured on the Intel chip.

## Smooth models

Enhancements > **Smooth Models** (off by default, OpenGL and Vulkan, `src/fusion/gfx/rounder.*`) makes
models that are near look round instead of angular.

- The game's vertex shader runs on the processor for these draws. That gives where each corner is in
  front of the camera. Edges are split in the middle, up to three times, and the new corners are moved out
  to where a curved surface through the old ones would be (the edge rule of curved PN triangles).
- An edge is split only where that shows: near the outline of the model, and when its middle moves by at
  least a fifth of a pixel of the 3DS's screen. Both triangles at an edge are split there, whatever their
  texture, so that there are no cracks.
- Edges stay straight where a mesh ends, where triangles meet at more than 80 degrees, and where the
  game lights the two sides with different normals. Surfaces that are hollow do not move, or there would be
  gaps around eyes and glasses that sit in them.
- What moves out goes back a little too, behind the planes of the old triangles. Otherwise it would hide
  patterns that lie flat on a model.
- Left alone: menus, what has edges of less than 7 pixels on the 3DS's screen, draws of more than 6,000
  triangles, and what reaches behind the camera. Also landscapes (their triangles mostly face one way, or
  they reach far), as paths and shadows would sink into them, and buildings and furniture (many of their
  triangles lie in one plane).
- **The lens** is measured with the vertex shader, as for sun shadows. Games squash and stretch their
  characters, so it counts only when two models agree on it.
- **Time:** how the triangles of a model hang together is kept from picture to picture, and a model that is
  drawn several times in a row is split only once. When all of it takes more than 4 ms for each refresh of
  the screen, only longer edges are split. The same goes when the game is slower than it should be, down
  to nothing at all. Then it stays so for half a minute, and up to four minutes when trying again was in
  vain. So it can happen that a slow game shows no difference.
- Checked with 35 games on Vulkan and 9 of them on OpenGL, together with the other enhancements in 3. All
  keep 94 % of their speed or more, and all of it once this has settled. It shows most in games with simple
  models that come near: Ocarina of Time 3D, Luigi's Mansion 2, Metroid: Samus Returns, Ace Attorney and
  Nintendogs. In two thirds of the games there is next to no difference, as their models are fine enough or
  too far away.
- The shader compiler for the processor divides exactly now (`RCP` and `RSQ`). It used an estimate with 12
  bits, which left thin gaps between models that the game draws in parts.
- Known limit: what lies on a surface as a mesh of its own, like eyes on a face, keeps its straight outer
  edge while the surface below is bent.

## Test scene

`tools/lantern-isle` is a small 3DS program of our own, an isle with a house, a windmill, a pond and a fox. Its
models, textures and code were made for Fusion3DS. It draws 30 pictures a second with about 440 things in each,
and the same refresh is always the same picture. The finished program is beside its source, so that nobody needs
devkitPro for the tests. No download has it.

- `tests "[.driver]"` plays it with the real renderers, without a window (`src/tests/fusion/test_scene.cpp`).
  `FUSION3DS_SCENE` names the program if the source is not on that machine.
- Each effect has to be in every picture of a camera trip. One that is missing for a single picture blinks,
  and the test names the refresh. This is how many pixels each effect of strength Normal changes by more than
  8 steps of 255 at 1x, over 120 refreshes, on Mesa's software drivers. Vulkan, OpenGL and OpenGL ES differ by
  less than 0.01 %:

  | Effect | On average | Least | Most |
  | --- | --- | --- | --- |
  | Ambient Occlusion | 9.8 % | 9.7 % | 10.0 % |
  | Rim Light | 5.2 % | 5.0 % | 5.3 % |
  | Sun Shadows | 8.0 % | 7.8 % | 8.2 % |
  | Smooth Models | 0.79 % | 0.75 % | 0.83 % |

- Two runs are the same to the last bit. So is every picture after all effects and three times the resolution
  were switched on and off again, from the second one on.
- **The pictures for the choice between Original and Enhanced** are drawn from it with exactly the settings that
  the two set. `tools/choice-pictures/make.py <the program tests>` makes `dist/choice/*.jpg`: a piece of the upper
  screen as it is on a monitor with 1080 rows, at its real size. The app has a picture of its own, because
  Enhanced has a lower resolution there. The fox's head is as angular as in Original, although Smooth Models is
  on: see the known limits.
- **Before each release**, `make.py --check <the program tests>` draws the pictures again and compares them with
  the files. It fails when the light and shadow effects or the resolution have changed, so that no old picture
  stays. Smooth Motion and Smooth Models cannot be seen in them. A new version of Mesa can make it fail, too.
  Then look at both.

Known limits: it is not a game. It has no light from the console's lighting unit, no fog, no shadows of its own,
no menus over the scene, and one vertex shader. The tests say that the effects work and do not blink, not that a
certain game looks right. It says nothing about freezes either, as it needs only a few shaders. The tests give
Smooth Models as much time as it needs, and the pictures give it none. In the view of the pictures it could make
the fox's head round, but that takes 21 ms for each refresh on one core of a server processor that runs at 3 GHz,
and players have 4 ms. What is left when it takes 9 ms is the picture that is there, so a processor has to be more
than twice as fast to show any of it. The scene was not played on a real graphics card yet.

## Fast forward

Azahar's Turbo under the name that most players know. Its speed is in Settings > General, 200% by default.
In the settings file the hotkeys keep their old names ("Turbo Mode (Hold)"), so what a player has chosen
stays. The new texts have no translations yet: other languages show them in English.

- Hold **Tab** while a game runs. The key only starts it while the game has the keyboard, so Tab still goes
  from one control to the next in settings, dialogs and on the home screen. It ends when the key is let go,
  the window loses the focus or the game stops.
- Emulation > **Fast forward** switches it on and off. Its check mark always shows what is true, whichever
  of the menu, the keys and the controller did it. After a game that started itself anew this takes up to
  a second.
- Whoever has a button of the 3DS or another hotkey on Tab keeps it, and gets no key for fast forward.
  There is no default key to switch it on and off, because Ctrl+Z (*Toggle Per-Application Speed*) only works
  without one, and none for controllers.

Sound keeps its pitch and has no gaps, whatever "Enable Audio Stretching" says. That setting is not changed.
Before, more sound was made than fits, and a tone at 200% was torn about 45 times a second.
`src/tests/audio_core/fast_forward.cpp` plays a tone of 440 Hz through the real classes, at 105% to 800%:

- no gaps and no jumps, neither while it lasts nor when it ends, and a pitch within 1%;
- one second after its end the sound is as close to the picture as before.

Above 400% a sound card that asks for more than 1,000 samples at a time still gets a few jumps. When a
plugin raises the speed, the sound is as before.

On Android it is in the menu of a running game, too, where the entry says "Back to Normal Speed" while it is
on. The button on the touch screen and the controller's hotkeys are the same as before. The menu and the button
were tried in BlueStacks with Mario Kart 7, on no phone yet.

With Vulkan and V-Sync the picture held fast forward back to the refresh rate of the monitor: 241% of 950% that
were possible at 144 Hz, and at 60 Hz it would have done nothing. Now the pictures no longer wait for the
monitor while the speed is above normal. Even so, the driver on the PC gave back only two of the window's
images per refresh, which made 481% at 144 Hz. So a picture is left out now if a newer one is there before the
window has room for it, and the newest one is always shown. `tests "[.driver]"` checks that with a window that
gives back an image every 0.1 seconds: 40 refreshes no longer take 3.4 seconds. On the PC, Mario Kart 7 now
reaches 690% at 144 Hz and 703% at 60 Hz with V-Sync at full screen (5x, CRT look), instead of 481 and 200%.
That is as fast as without V-Sync. On Android, tried in BlueStacks, it reaches 380 to 399% at a limit of 400%,
with V-Sync and without. Older versions of Android may wait all the same. On a Mac nothing is left out, because
MoltenVK never says that the window has no room. With "asynchronous presentation" off nothing is left out
either.

## Save states

A state no longer holds the path of the user folder, which has the name of the player's account in it. It
also goes on in the right place when the user folder has moved since. States made by the same build load as
before. A state of a small program was saved, its folder renamed and the state loaded: same pictures, and
nothing was written to the old place. `src/tests/core/file_sys/state_paths.cpp` tests the paths.

An Amiibo that was loaded from another folder is still in the state with its full path.

Loading a state takes the console apart and builds it again, while the window goes on.
`src/tests/core/savestate.cpp` loads good and damaged states with the Software renderer. A made-up program
did the same in the desktop app with Vulkan, OpenGL and the Software renderer, also while it was paused.

- With the Software renderer, loading a state ended the program within a few tries, because the window looked
  at a renderer that was gone. A screenshot during a load did the same with OpenGL, and was lost with Vulkan.
  Now it is taken as soon as the state is there.
- A video that is being recorded ends when a state is loaded, as before, but without using the renderer that is
  gone. The menu shows it as being recorded until it is clicked. Only tested with a stand-in for FFmpeg.
- A state that is cut off, damaged, of another game or of another version leaves the running game as it is, and
  a message says why. The message about another version offered "Quit Application" first. It only has OK now.
- If a state turns out to be unusable only halfway, the old game is gone by then. The game starts again from
  the beginning, and the message says so. Before, it stood still or the program ended.
- With LLE audio, loading a state ended the program. Now it is refused, and the message says what to change.
- While a movie plays in Read-Only Mode, a state that was made during the same playback could not be loaded, and
  the game stood still afterwards.
- A screenshot folder that was deleted is made again. If a picture cannot be saved, a message says so. With the
  Software renderer a message says that there are no screenshots.
- An applet that opens in a game for the New 3DS, such as the real keyboard, no longer leaves the game with the
  applet's CPU speed.
- A state is written beside the old one, sent to the drive, read back and compared, and only then takes its
  place. If the program or the PC dies on the way, or the drive is full, the older state in the slot is still
  there. The message about a state that could not be saved says so. Before, the old state was cut to nothing
  first. The game stands still for about as long as the drive needs for that. The log has the times.
  `src/tests/common/file_util.cpp` kills a program 30 times while it writes, and gives it a full drive.
- A new state has a checksum. If any bit of its data changed, it is refused and the game goes on. States of the
  same build without one load as before. A file that says it needs more than 1 GB unpacked is refused, too.
- Right after loading a state the speed could show a negative number, or one that was much too high. Now it is
  measured anew from the state on.
- Known limit: on Android, if the app may use its folder only through the system's file picker, a state is still
  written in place of the old one.
- Known limit: homebrew without a title ID, such as most `.3dsx` files, can save states on the desktop, but the
  menu does not offer them for loading.
- The Android app has the same guard around the picture during a load. Tried in BlueStacks, not on a phone.

## Texture packs

`src/tests/video_core/custom_textures.cpp` shows made-up packs through the real texture cache, without a
game. `tests "[.vulkan]"` runs it on a graphics card or on lavapipe. `pack_life.cpp` there lives like a game with
a pack: hundreds of textures of all formats and sizes, with smaller levels and as cube maps, which the game also
draws into, fills, copies and changes. It passes when the Khronos validation layer finds nothing wrong with what
goes to the graphics card, and is left out without the layer: `tests "A game with a texture pack*"`.

- With Vulkan, a texture filter and a raised resolution, the pictures of a pack were invisible. They are
  shown now, as they are in the pack. OpenGL also puts the filter over them, as before.
- When a game changes a texture but not its smaller copies, the last picture of the pack stays until the next
  one is read. Before, the game's own small picture was put into a corner of it.
- A pack may have its own smaller pictures for what is far away. With a texture filter and a raised resolution
  they were not used: Vulkan made them from the largest picture, and OpenGL showed them black or did the same.
  They are used now. Those that a pack lacks are made from the largest, where there was black or anything before.
- With asynchronous loading, a smaller picture that was read before the largest one was lost. It waits now.
- A picture that is too small for all levels of a texture, like one of a single pixel to hide something, was
  not shown on OpenGL.
- A `pack.json` that is empty, cut off or lacks one of its three options ended the program. Now it counts as
  if there was none, and a message names the file. An entry that is not a hexadecimal hash with file names
  is left out, and the others are used. `src/fusion/gfx/pack_files.*` reads the file.
- The first dump of a game's textures lacked its `pack.json`, because the folder was not there yet. Without that
  file the names of the pictures count as the old kind, so none of them fitted when they were used as a pack.
  Dumps made while the game had an empty folder for a pack, which is made by itself, had names of the old kind
  and a `pack.json` that said otherwise. Now the file is always there and says what the names are. A dump of
  0.1.0 without the file gets it by dumping once more into the same folder.
- A damaged picture is left out, and the game's own is shown if the texture did not show a picture of the
  pack before. PNG files were read safely before. For DDS and KTX files nothing looked whether the file is as
  long as its header says, and a file that was cut off was read past its end. Pictures over 16384 pixels, or
  larger than the graphics card takes, are left out too.
- With asynchronous loading, a picture that `pack.json` names for several textures could be shown upside down
  or empty when two of them came at once. The second one waits now until the file is read.
- KTX files with ASTC 6x6 or 8x6 blocks were read past their end even when they were fine.
- A pack is searched only by the bytes of a texture. The memory of a picture that a game is about to draw, or
  of a depth buffer, is often nothing but zeros at the start of a game, and so is an empty texture. A pack that
  was made from the dump of a game's start can have a picture for that, or for some rows of zeros. It took the
  place of the draw target or the depth buffer then: with Vulkan the game drew past the edge of a small image,
  or used a picture with colors as its depth buffer, and lavapipe crashed. OpenGL cuts or leaves out such draws.
  Now a pack's picture takes the place of what is shown and of nothing else. The texture code of 0.1.0-beta3
  gives the graphics card the same wrong orders in our test. On the PC with the RTX 4070 Ti, Mario Kart 7 lost
  the graphics card again and again with such a pack on Vulkan. With the repair, 10 runs went well, and the menu
  is the same as with OpenGL to the dot.
- Not repaired: when a game changes only a part of a texture for which the pack has a picture, that picture stays
  as it is. No game has been seen to do that.
- What a game copies, fills or draws into a texture that shows a picture of the pack is shown and goes to the
  console's memory as the game made it. Before, it landed in the picture of the pack, in the wrong place.
- With asynchronous loading, a picture that was read late covered what the game had drawn there meanwhile.
- The faces of cube maps, textures whose size is no multiple of 8, and pictures that a game copies from memory
  to a screen show the whole picture of a pack, whatever its size. Before, it was cut to the size of the game's
  own, or read past its edge. With asynchronous loading, cube maps did not show pictures of a pack at all.
- A shadow map is never replaced by a picture of a pack. An empty one was, and its shadows went wrong.
- When a game wrote the largest picture of a texture again and kept the smaller ones, the pack's picture went to
  the graphics card in the middle of a drawing, unless it was loaded asynchronously. Vulkan forbids that.
- With Vulkan and a raised resolution, also without a pack: a texture that got its resolution only later, as
  with a texture filter when its image is used again, was drawn into without being made for that.
- Known limit, from Azahar: the validation layer's check of synchronization, which the test leaves off, finds
  missing waits between drawing a picture and reading it, with and without a pack.
- Known limit: on Android the damaged file is only named in the log.
- Known limit: smaller pictures that a pack with compressed files (DDS, KTX) lacks cannot be made, except on
  OpenGL with a filter.
- When a game used the memory of a texture in another format at a raised resolution, only an enlarged corner of
  the pack's picture was left. It stays whole now.
- Known limit, as in 0.1.0: a cube map keeps its old picture when the game draws one of its faces again at
  another resolution than before.
- Known limit: cube maps have the size of the game's own pictures, so larger ones of a pack are made smaller.
  With OpenGL, compressed files (DDS, KTX) leave them black.
- Known limit, as in 0.1.0: when a texture shows a picture of the pack and the game changes it to something for
  which the pack has no picture, or only a damaged one, the old picture of the pack stays.

## Shaders for the whole screen

Enhancements > **Post-Processing Shader** lists the `.glsl` files of the shaders folder. Only OpenGL uses them.

- The list is shown only while OpenGL is the renderer. It appears and goes away as soon as another one is
  chosen on the Graphics page. With Vulkan it was there but did nothing.
- The choice is kept with side by side, full width side by side and Cardboard VR, too. There it was shown
  and used, but never stored.
- With another renderer the last choice stays stored. Before, OK could replace it with "None".
- Known limit: when only one game uses OpenGL by its own settings, the list appears while that game runs, or
  after OpenGL is chosen for all games. There is one choice for all games.

## Settings of one game

A game's own settings end with the game. `src/tests/common/settings.cpp` checks that none is left.

- Eight of them stayed: asynchronous loading of texture packs, the limit of turbo speed, the region, the
  system modules for online play, the simulated headphones, the optimizer for Vulkan shaders, the detection of
  the display's refresh rate, and the folder for screenshots. They were shown for all games, and homebrew,
  which has no settings of its own, ran with them.
- None of the game's own settings was taken back when it could not start, or when it ended through an error
  message or because the next game was started.
- After such an end the button for the renderer in the status bar stayed gray. It can be used again.
- **When the game ends while the settings or its properties are open**, its own values are taken back once
  they are closed. The page still shows them, and OK would write them for all games. A game that is chosen
  meanwhile, from the Finder of a Mac for example, starts after that.
- **While a game runs**, only its own properties open. Those of another game would bring the settings of that
  game into the running one.
- The menu shows the layout that the running game has for itself, so the first press of Swap Screens counts.
- "Reset All Settings" takes the settings away when the program ends. Before, they were written again then.
- When another game is started or the window is closed during a recording, the video is finished first. Before,
  closing could leave Fusion3DS running without a window. This was tried with a stand-in for FFmpeg, which is
  off in our builds.
- Known limit: a program that another one has started, as the HOME Menu does, runs with the settings of the
  first. It gets its own when it is started from the list. Only a look that is kept goes to the right one.
- Known limit: a few things in the properties of a game have no choice for one game, and OK changes them for
  all: the size and the place of the small screen, the gap between the screens, the custom layout, and most of
  the page Debug.

### Game profiles

A profile is one small text file, `.fusionprofile`, with the settings of a game: its screens, look, effects
and what helps it to run. `src/fusion/profile/game_profile.{h,cpp}` has the list of the settings, reads and
writes the text and checks every value. It is the same for the computer and Android, and says words instead
of the numbers in our settings files, which differ between them.

- **Computer:** right-click a game > Game Profile, or Emulation > Game Profile while it runs. A file can also
  be dropped on the window. **Android:** the page of a game > Game Profile.
- The player sees what would change and can leave parts out. The resolution is left out at first, because it
  depends on the device.
- The settings from before are kept in `config/custom/<title id>.before-profile`, until they are brought back
  or the next profile is used.
- A profile for another game is refused. One for the same title from another region is not.
- Not in it: a custom layout, whose places are kept for all games, and everything of the device, such as the
  graphics card, sound, folders and buttons.
- Known limit: while the game runs, some settings only work after its next start.
- While the game runs, a profile is compared with what is on the screen, also with a layout that was only
  chosen until the game ends. Only what the player takes over goes into the file of the game.

## Encrypted and damaged files

A game or a CIA file that is still encrypted cannot be played or installed. The message says so, asks to dump
the file again from the player's own 3DS without encryption, and links to the help page. The list of games
says the same in place of the title. No tools or keys are named.

- If the code of a game cannot be unpacked, the message says that the file is most likely damaged and asks to dump it
  again. Before, it was a general error. The recompiler says the same. A size of more than 256 MB is refused, as
  damaged files asked for up to 4 GB.
- On Android the messages for a game and for a CIA file say this too. The second is a notification and has no
  link. The home screen only shows the file's name, and a tap on it brings the message.
- Known limit: these texts are English in every language on a computer, as they are new. The two titles were
  kept, and are still translated. The Android app has older, shorter ones in 13 other languages.
- Known limit: the link needs a mouse. A controller only reaches the button.

## Pictures that go back to the console's memory

When a game reads a picture that the graphics card has drawn, the emulator first reads it back from the card
and writes it to the console's memory. For that it waits until the card has finished all it was given, so a
game that causes this on every refresh of the screen is slow however fast the card is.

- **In the log:** the line about the speed, every ten seconds, ends with how often this happened for each
  refresh, how much was read, and how long the emulation waited for it. A second line, "Readbacks per refresh",
  says what caused it: the six causes that cost the most time, each with the picture that was read back and the
  picture that needed it. It is always on and there is no line when nothing was read back.
- **Pictures made of columns:** some games put a picture together out of columns, which they copy into it one
  after the other. Before each copy 0.1.0 fetched what lies beside the column from the graphics card, although
  the next column replaces it. Now that stays where it is until something needs it. Luigi's Mansion: Dark Moon
  runs 1.6 times as fast: 116 to 185 % recompiled and 102 to 166 % with the JIT, with 0.003 readbacks for each
  refresh instead of 1.92 (i5-12600K, RTX 4070 Ti, Vulkan at 3x, middle of three runs). OpenGL gains less, 190
  to 209 %. In 16 scenes from 15 games none of 19,200 pictures was different from 0.1.0. The log says how many
  columns were copied without a readback.
- All parts of one picture that a game asks for are read back at once.
- When memory is used for a picture of another format whose rows have as many bytes, what was there is read
  back now. 0.1.0 took it for something else and did not load it, so a game could see an old picture there.
- **Costs:** a game that uses memory again like this and then draws over all of it waits where 0.1.0 did not,
  because the emulator cannot know that nothing of it is needed. The log marks these readbacks with "not in
  0.1.0". A game that copies a single column and then uses the whole picture still waits once, and what lies
  beside the column is loaded row by row, which takes one or two milliseconds more, or up to six for a picture
  of 1,024 rows that is not in tiles (software drivers). If the column is in the middle of the rows it waits
  twice, and the column is then as sharp as on the console.
  None of the 16 scenes pays these costs: none waited more often than with 0.1.0. Kid Icarus: Uprising is as fast
  as before, 865 against 901 % in the middle of four runs that differ by up to 26 %.
- With Vulkan, the graphics card now waits for the right pictures between two passes. A room in Pokémon Ultra
  Sun became about 6 % slower on the same PC, 1382 to 1299 %, probably through that. The other 15 scenes stayed
  within 3 %, where two runs of one version differ by up to 30 %.
- When a game reads a picture in another format whose pixels are as large, the graphics card converts what it
  has of the picture. In 0.1.0 the rest then counted as loaded too, so the game could see an old picture there.
  Now the rest is loaded, which can take one or two waits, also marked "not in 0.1.0". Of 400 made-up runs with
  two such formats 65 were wrong in the way of 0.1.0 and none is now. The repair took 6 % more readbacks there.
  It stays on with `FUSION3DS_WHOLE_COPIES=1`. A picture in the console's size is made larger first when it is
  converted for a draw at a higher resolution. Only a corner of it arrived before. With OpenGL, a converted
  part could also land in the wrong rows.
- **To compare:** start the program with the environment variable `FUSION3DS_WHOLE_COPIES=1` to get the way of
  0.1.0 back. The log says that it is set.
- **Old fills (0.4.0).** A fill of a large piece of memory, as when a game clears all of it at the start, stayed
  in the cache for as long as something of it was left, and brought what is below each draw target back from the
  graphics card. Now a fill of which nothing is left there does not count for a draw target. Measured with the
  0.4.0 before its release (i5-12600K, RTX 4070 Ti, Windows 10, 3x), with and without:

  | Game | Speed before, now | Waits per refresh before, now |
  | --- | --- | --- |
  | Paper Mario: Sticker Star, Vulkan | 120, 1,134 % | 1.98, 0 |
  | Paper Mario: Sticker Star, OpenGL | 993, 2,052 % | 1.98, 0 |
  | Super Smash Bros., Vulkan | 594, 950 % | 0.10, 0 |
  | Kid Icarus: Uprising, in a level, Vulkan | 836, 1,034 % | 4.00, 0 |

  45 games ran for 3,000 refreshes from their start, and 90 saved scenes from 35 of them for 600 refreshes. The
  other games kept their speed, and the scenes and the other 44 games their pictures.
- **Costs:** a game that draws over only a part of the target can see an old picture in the rest, as it did
  before when there was no old fill. Only one place is known: two refreshes at the start of the fade to the
  title of Paper Mario, where the plain lower screen is up to 16 of 255 levels too bright.
  `FUSION3DS_KEEP_OLD_FILLS=1` brings the waits back, to compare.
- One wait costs about 3.5 ms with Vulkan and 0.4 ms with OpenGL in Paper Mario. Why is not known. A guess: with
  Vulkan the graphics card gets all of the work only when the wait begins.
- Known limit, as in 0.1.0: when memory is used for a picture whose rows really have another length, what was
  there is not loaded. That costs no time, but a game that needs it sees an old picture. After a single column
  this can also happen where 0.1.0 was right, because 0.1.0 had already waited for the column (2 of 400 made-up
  runs, against 118 that were wrong in 0.1.0 and are right now).
- With Vulkan, a fill now reaches the smaller levels of a texture, also when it covers only a part of one. In
  0.1.0 it went into the largest one. So did a picture in another format that the graphics card converted for a
  smaller level, with Vulkan and OpenGL.
- When the memory of a texture with smaller levels is used for a picture that begins in one level and ends in
  the next, that is no longer copied past the edge, which ended the program with Mesa's Vulkan driver. A draw
  to such a place or to a smaller level, and a copy of a level into the rows of a larger picture, ended it with
  every driver. None of this waits more than before. In 200 short made-up runs with such textures 63 ended the
  program before, and none does now.
- With Vulkan, a depth buffer whose size is not a power of two gave a game the depth of the wrong pixel in 5 %
  of the picture, or 10 % at 3x. Now it is the right one.
- Known limit, as in 0.1.0: with OpenGL, a depth buffer that a game reads as colors lacks its stencil part.
- Known limit, as in 0.1.0: with hardware anti-aliasing, a picture that a game reads in another format can be
  empty or old. Made-up cases show it, but none of them draws like a game does.
- Parts of a picture that begin in the middle of a row are now written correctly. In 0.1.0 such a part, when
  it was longer than one row, was taken from the start of the row, so the game found it shifted. The same goes
  for parts of 24-bit pictures that begin or end inside a pixel. Only pictures whose rows are stored one after
  the other had the fault, and no game is known in which it showed.
  `src/tests/video_core/readbacks.cpp` tests this for all formats.
- The same file has tests that play made-up draws, fills and copies in any order and compare the memory with
  what plain copies give. They need a graphics card with Vulkan or lavapipe: `tests "[.vulkan]"`. Some also run
  with OpenGL: `tests "[.opengl]"`.

## Known shaders with Vulkan

Before the graphics card can draw something in a new way, its driver has to build a pipeline for it, and the game
waits meanwhile. Which pipelines a game has used is kept in a list, and they are built when the game starts
again. All of this is only for Vulkan, and always on.

- **The loading screen waits for them,** for 10 seconds at most. "Loading Known Shaders 57 / 312" says how many
  are there, on Android "Building Known Shaders". Before, the game began while they were still being built, and
  stood still for each one that it needed. What is not ready in time is built during the game. A pipeline that
  the driver still has in its own cache should take only a moment. That was not measured, because Mesa's software
  Vulkan keeps none.
- Stopping the game or closing the program ends this wait. Only the pipelines that have begun are finished first.
  Another title in the same game, such as an applet, and a loaded state show no loading screen and do not wait.
- **What the game needs now goes first.** Before, it waited for all that had been queued earlier. The thread
  that needs a pipeline builds it itself if no other has begun with it, so nothing can wait for ever.
- **Closing a game** and loading a state no longer wait until all known pipelines are built, only for the ones
  that have begun.

Measured with Mesa's software Vulkan on 4 threads, which gives two workers, with a driver that was made to take
20 ms for each of 300 known pipelines. Middle of three runs:

| | 0.2.0 | Now |
| --- | --- | --- |
| Loading screen | 9 ms | 3.5 s |
| Longest wait for one of 40 that the game then needs | 1753 ms | 3 ms |
| The same after a loaded state, without a loading screen | 1745 ms | 28 ms |
| Until all known ones are built, while the game needs 40 of them | 4.8 s | 3.3 s |
| Closing the game while they are built | 3.4 s | 13 ms |
| Changing the title while they are built | 2 ms | 18 ms |
| Longest wait for a new one with an empty list | 28 ms | 28 ms |

A worker that is kept free for what is needed at once was tried as well. With two workers it made the loading
screen take 7.2 s and gave nothing in return, so all of them build.

- A pipeline that is needed for the first time ever still makes the game wait for the driver. Only the list
  helps, so only from the second time on.
- The first start of a game after an update of the driver is the longest one, because the driver builds all of its
  pipelines again. After an update of Fusion3DS the shaders are translated again, as in 0.2.0. That comes before
  the 10 seconds begin, and if they come out the same, the driver can still have the pipelines.
- The driver's own cache is written every five minutes during a game if there is something new, and after a long
  build at the start, not only when the game ends. The old file stays until the new one is complete.
- The line about the speed in the log says how long drawing waited: "pipelines made in 420 ms, waited 35 ms for
  2". What is built in the background counts only for the first number.
- **Repaired:** a change of the title, as when a game opens an applet, could end the program, because the shaders
  and pipelines of the old title were still being made while their list and the driver's cache were thrown
  away. `tests "[.vulkan]"` changes titles with a slow driver. With 0.2.0 it crashes, and the address sanitizer
  names both places.
- **Repaired:** when a list is damaged in the middle, a new one takes its place. The pipelines from before the
  damage that the game used that day were missing in it, so the next start did not know them.
- Ending the program while known pipelines were built made the next start say "Shader Cache Crash" without
  loading the game. That now takes two times in a row, so that a driver that crashes each time is still found.

`src/tests/common/build_queue.cpp` tests the queue without graphics, `src/tests/fusion/pipeline_queue.cpp` the
rest. Its last test runs the whole console: titles and renderers change while a slow driver builds, and each
picture is the same as before.

The desktop app was run with a small 3DS program of our own, whose 12 known pipelines took 400 ms each. The
longest refresh of the first ten seconds went from 855 to 160 ms, about as long as any other there, because the
processor draws. The loading screen took 2.6 s for it. Closing the window during the wait ended the app in 0.5 s,
with 1.5 s for each pipeline. It was also killed twice in a row during the wait. The third start then showed
the message, and "Continue" went on and built them all. In a trial that is not among the tests, states of the
same program were loaded 48 times, one soon after the other, while a slow driver still built. The address
sanitizer had nothing to report. Lists from 0.2.0 were read and used, and 0.2.0 could read them again afterwards.

On a PC with an RTX 4070 Ti, Mario Kart 7 was started and stopped 20 times. When the program may only use one
processor core, the wait ends after 10.1 s with 956 of 1,093 pipelines, and Stop, closing the window and
starting another game work during it. Not tried on a phone.

### Fewer freezes, a trial

"Fewer freezes (experimental)" under Graphics, Advanced on a computer, "Fewer Freezes (Experimental)" in the
graphics settings on Android. Off by default, and nothing changes while it is off. Only for Vulkan.

A pipeline that is needed for the first time ever makes the game wait. With this on, the processor runs the
vertex shader of such a draw, and a pipeline with a small vertex shader of our own draws the result, until the
driver has built the right one in the background. The small one also has to be built, but many things share it.

- **The picture has to be the same either way.** Games draw things in several layers that only show where the
  depth is equal, so the last bit counts. A draw may be made by the processor only if each corner is where the
  graphics card puts it, bit for bit, and in the same order. So with this on, the vertex shaders add, multiply and
  divide in the same steps as the processor does. A division and a root are corrected with whole numbers to the
  nearest result, which is what the processor gives.
- **The card is asked first.** When a game starts, 19 kinds of calculations and two meshes are drawn both ways and
  compared (0.4 to 0.8 s with Mesa's software Vulkan, once in each run of the program). If one of the 4,864
  positions or one pixel is not the same, nothing changes. The log says which: "Fewer freezes: the graphics card
  is exact enough", or "not exact enough, so nothing changes".
- `tests "[.exact]"` asks each card of a computer without a game and prints a line that begins with "ANSWER".
- What a graphics card may calculate in its own way is left to it: a position that comes from a power or a
  logarithm, and shaders with one loop in another, a jump that cannot be followed or an end in the middle of a call.
  The same for meshes that give a vertex fewer bytes than its attributes take. The game waits for those as before.
- Intel's driver for Windows (101.7088, UHD 770) gives a register a wrong value after a jump that is written
  as a loop without an end, and calculates wrong with an infinite number that is written in the shader. The first
  one also shows with the setting off, so for that driver such loops have an end now, in OpenGL too. The check
  draws both cases.
- On cards without `VK_KHR_fragment_shader_barycentric`, lit things are left to the card as well. They need a
  geometry shader there. Android and Macs do without it, so there the processor may draw lit things. Numbers that
  are too small for a normal float, and comparisons with undefined ones, are not promised to be the same. The check
  shows both, but does not count them.
- With Sun Shadows, a thing counts as ready only when the pipeline for its shadow is ready too, so no shadow comes
  late.
- With NVIDIA's driver, a draw still waits if there is a pipeline with the same shaders: the driver then has the
  next one almost at once. This comes from the earlier trial below. Here it was only tried with a test driver.
- When it is switched on or off, all shaders of each game are translated again at its next start, so that one takes
  longer.
- The line about the speed in the log says "12 draws on the processor in 1.5 ms" if there were any.

**On a PC** with Windows, a Core i5-12600K and an RTX 4070 Ti (driver 580.88). Each game was started from a state
in a place that it had not seen, with the caches of the program and the driver empty, at normal speed for 1,200
refreshes, three times each way:

| Longest freeze | Off | On |
| --- | --- | --- |
| Mario Kart 7, after the first moment | 111 to 113 ms | 32 to 35 ms |
| Ocarina of Time 3D | 309 to 317 ms | 26 to 32 ms |
| Pokémon Ultra Sun, a battle begins | 264 to 394 ms | 53 to 104 ms |
| The first moment after loading, Mario Kart 7 | 444 to 461 ms | 153 to 216 ms |
| The same, Ocarina of Time 3D | 677 to 701 ms | 81 to 86 ms |
| The same, Pokémon Ultra Sun | 722 to 744 ms | 177 to 251 ms |

Once everything is built, it costs no speed that could be measured (Mario Kart 7, Xenoblade Chronicles 3D and Ocarina
of Time 3D at 1x, 10x and 4x with Enhanced, without a limit). `tests "[.exact]"` finds no difference on the RTX
4070 Ti and on the UHD 770 of the same PC, and every vertex shader that was collected from games there (250 cases)
gets positions that are the same. In BlueStacks on that PC the check took 0.6 s and found no difference that
counts, and Mario Kart 7 and Ocarina of Time 3D ran with it. Not tried on a phone or a Mac.

With Mesa's software Vulkan and with SwiftShader:

| | With the shaders of today | With this on |
| --- | --- | --- |
| Positions and pixels that are not the same, of 60,726, Mesa | 21,875 | 0 |
| The same, of 60,730, SwiftShader | 11,698 | 0 |
| Random pictures that are not the same if the processor draws | 14 of 20 | 0 of 6,506 |
| 60 pictures of Lantern Isle with Enhanced, 58,440 draws on the processor | | all the same |
| Time for a picture with 10 new pipelines, a driver that takes 400 ms for each and nothing for the small ones | 2.3 to 3.0 s | 0.1 to 0.2 s |

The random pictures (`src/tests/fusion/processor_first.cpp`) have 4 to 12 meshes with random vertex shaders, all
kinds of attributes, indices and topologies, light, textures, depth with W and a clip plane, each mesh in two
layers. They are drawn by the card, by the processor and by both at random. A third of them goes through the
optimizer for SPIR-V, which is off by default. With it, Mesa's software Vulkan draws a shader wrong in three more
(rounds 4466, 5870 and 6381) and crashes in one (5213), which the table does not count. That is not because of the
processor: the card draws the same as the processor without the optimizer, and is just as wrong with "Fewer
freezes" off. 60 pictures were drawn with SwiftShader too, and all were the same. After some repairs, 1,500 were
drawn again: none was different, and Mesa drew one more wrong with the optimizer.

An earlier trial without the rule about the position left some hundred wrong dots in Pokémon Ultra Sun.

## Looks of the screen

A look changes how the finished picture is shown, not what the game draws: a pattern, colors, or both.
`src/fusion/gfx/screen_look.*` holds the looks, their sliders and their numbers,
`host_shaders/screen_look.frag` draws them. The looks are **LCD grid**, **3DS panel**, **3DS colors**,
**CRT**, **Sharp pixels**, **Vivid** and **Black and white**. Any other mix of the sliders is "Your own".

- A look is a short text in the setting `screen_look`, such as `pattern=lcd colors=3ds gap=18`, so it can be
  copied and sent to others. `off` is the start value. Words that the program does not know are left out.
- **Patterns** sit on the console's own pixels (400 by 240 above, 427 or 560 with widescreen, 320 by 240
  below), whatever the internal resolution, the layout or the rotation. How much of a monitor pixel a line
  covers is worked out exactly, so nothing shimmers at odd sizes.
- **Too small:** the grid and the CRT need about 3 monitor pixels for each pixel of the console, the 3DS
  panel about 6. With fewer the pattern fades out, down to nothing at 2.25 and at 3, instead of making false
  stripes. The picture keeps its brightness while it does. One screen gets 4.5 on a full 1080p monitor and 6
  at 1440p; both screens above each other get half of that. So the 3DS panel is only half as strong with one
  screen at 1080p, and the grid cannot be seen with both.
- **3DS colors** are close to a real 3DS screen, not exact. The middle tones are brighter than on a monitor
  and the colors a little weaker. As measured, blue is much brighter in the middle than red and green, which
  turns grays blue on a monitor. "3DS" therefore has one curve for all three colors, as bright as the measured
  ones together, and grays stay neutral. "3DS, as measured" and "New 3DS XL, as measured" are there to choose,
  too.
- **Where the colors come from:** `tools/look-colors/from_readings.py` works the numbers out of what a
  colorimeter (Calibrite Display Plus HL) read from the upper screens of one 3DS and one New 3DS XL with an
  IPS screen, each set to 80 cd/m². Both were measured by pica200 and are dated December 21, 2024. The readings
  are in the [Handheld Color Space Project](https://github.com/Brankale/Handheld-Color-Space-Project), which
  marks its data for these two consoles as incomplete or possibly unreliable. The smooth curves are at most 2
  of 255 steps off the readings of the 3DS and 3 off those of the New 3DS XL.
- **While the game is paused** another look is seen at once. The last picture is drawn again, and the game
  notices nothing of it. After saving a state during the pause, that picture is at 1x until the game goes on.
- **Screenshots and videos** show the look too. With a pattern on they are at least 3 times as large as the
  console's screens, for the 3DS panel 6 times, so that the pattern has room, even if a smaller size is set.
  A look that is only about colors, or none, leaves the size as it was. This may show a pattern for which the
  window itself is too small. A picture is not made larger than 4,096 pixels for it, as encoders for videos
  often take no more, a custom layout keeps its size, and a program that asks for a picture over the scripting
  port gets the size it asked for. Videos, which need OpenGL, get their size when they begin. One of the 3DS
  panel has 2,400 by 2,880 pixels, so recording it slows most computers down.
- **What a look costs:** the line "Speed" that the log gets every ten seconds says how long the graphics card
  takes to draw the window, "window drawn in 0.35 by the graphics card", in milliseconds. So the same place
  can be compared with a look and without. OpenGL ES, phones and Macs do not tell it.
- **On the PC** it is chosen under Settings > Graphics > Enhancements, for all games or in the properties of
  one game. "Adjust..." opens a small window with the sliders that belong to the pattern, the colors, "Copy
  as text", "Paste text" and "Reset".
- **While a game runs**, View > Screen look... opens the same window beside it (`citra_qt/screen_look.*`),
  and every change shows at once. "Only this game" writes the look into the file of that game and "All games"
  into the settings for all, which also takes away what the game had for itself. No other setting is
  written. Cancel, Escape and the end of the game bring back the look from before.
- The window says when the picture is too small for the pattern, and that the software renderer and the 3D
  modes Anaglyph and Interlaced show no look. The look stays chosen. If the driver could not draw a look, the
  window and the settings say so, also on Android.
- The hotkey "Next Screen Look" goes through the looks and writes nothing. What it shows stays until the game
  ends or a look is chosen in the settings. It has no key at first. One of the player's own stays among them,
  and the window can keep what the hotkey has found.
- **On Android** it is chosen in the graphics settings, for all games or for one. The list has the ready
  looks. Below it, the text of any look can be pasted or copied. There are no sliders.
- The look reaches the renderer as numbers. The window changes it without the settings being applied again,
  which would restart sound and controllers. A look that is only tried out is kept apart from the setting
  (`Fusion::Look::Try`), so it cannot get into a file.
- `src/tests/fusion/screen_look.cpp` tests the texts, the numbers, the brightness at five sizes, the colors
  and that the shaders compile for Vulkan, OpenGL and OpenGL ES. `screen_look_reference.*` does the same as
  the shaders in C++. Mesa's software OpenGL and OpenGL ES draw the same as that to within one step of
  255, at eight sizes, in all four rotations and upside down as in videos. With textures of 8 bits as in a
  game, there and on Mesa's software Vulkan, their rounding changes single pixels by up to 20 steps, 0.3 on
  average.
- Vulkan, OpenGL and OpenGL ES draw the looks in every layout, with both eyes side by side and in Cardboard
  VR. In Anaglyph and the interlaced modes there is no look, as these mix both eyes into one picture. If a
  driver cannot draw the looks, they stay off until the game starts again, and the log has the reason. If a
  shader file is chosen for OpenGL as well, the look goes before it.
- `src/tests/fusion/picture_bench.*` draws a made-up picture with the real renderers, without a game or a
  window, and gives back what they show. `tests "[.driver]"` compares that with the C++ version on Mesa's
  software Vulkan, OpenGL and OpenGL ES: all ready looks at 1x, 2x and 3x and three sizes, two looks in 14
  layouts and modes, and the grid at 1x to 6x. The pictures are 0.23 steps of 255 off or less on average. At
  1x and 3x no pixel is more than 2 off with the patterns and with black and white. At 2x single pixels are 4
  off with the grid and 12 with the panel, and at any resolution up to 5 with 3DS colors and 9 with Vivid:
  the driver's own smoothing already differs by a step or two, and these magnify it. With looks off, the
  pictures in all 18 layouts and modes are the same as before, to the last bit.
- `fusion_look_preview` (`-DENABLE_LAUNCHER_PREVIEW=ON`, source in `tools/look-preview`) starts the program
  with an empty user folder and three tiny programs of its own. `driver.*` there has what other programs of
  this kind need, too. It goes through the pages and the window by
  itself, saves pictures of them and checks what is shown, what each file has in it afterwards and that a
  controller gets to every slider and button. It also stops a game at many moments while it starts, lets games
  end while the settings are open, chooses one then, starts one from another, and resets all settings.
  With `--only sun` it goes only through the window for the sun, which it does before that otherwise.
  `tools/checks/android_settings.py` compares the looks in the Android app with those in the C++ code.

Known limits: the pattern is that of the upper screen of an old 3DS on both screens. The colors were measured
on one console of each kind, and screens differ. The window beside a game needs a mouse or a keyboard, because the
controller belongs to the game; the hotkey can be put on a controller. A program without an ID (`.3dsx`,
`.elf`) cannot have a look of its own, only the one for all games. Wayland does not let a program choose the
place of a window, so there it can open in front of the picture. Nothing of the looks was tried on a phone.

On a PC with an RTX 4070 Ti the looks were seen with Vulkan and OpenGL in Mario Kart 7, full screen at
2560x1440: sharp, in the right colors and without flicker, also when they were changed during a pause. With both
screens and Vulkan the card takes 0.1 ms to draw the window without a look, 1.1 with the grid, 1.2 with the 3DS
panel, 2.1 with the CRT and 0.2 to 1.0 with the others. One screen alone takes up to 0.3 ms more.

## Exported games

A recompiled game can be exported on Windows: **Export** on its page, or Recompiled Code > Export This Game.
That makes a folder that starts only this game (`src/fusion/standalone`).

- In the folder: this program under the name of the game and with its icon, the whole game, its update and DLC,
  the recompiled code, the player's save, extra data, Miis, texture packs, mods, cheats and settings, and the
  known shaders. Not in it: anything of other games, system files, keys, save states, play time, accounts, the
  recompiler, and what only fits to this computer, such as the number of the graphics card.
- `standalone.json` beside the program names the game. With it, the program opens the game at once, and its
  user folder is `user` beside it. Esc opens a menu to go on, choose a layout, change settings,
  restart or quit. On a controller, HOME does, or START and SELECT held together for 0.6 seconds, and the menu can
  be used with it.
- The exported game has a save of its own. Exporting to the same folder again renews the program, the code, the
  game and its update, and keeps save and settings there.
- The program is copied last, so a folder that is not complete does not start. If a new export stops or fails,
  its folder is removed.
- Nothing is written into a folder that holds other things.
- Tried on Windows 10 with A Link Between Worlds (OpenGL, sound, save, moved folder, second export, stopped
  export) and Xenoblade Chronicles 3D with its update, 2026-12-31. A controller only on Linux.
- Windows allows 260 letters for a path. With 119 in that of the folder, A Link Between Worlds did not find its
  save and wrote an empty one. `NativePath` in `file_util.cpp` takes that limit away. On Windows 10, saves
  with paths of 284 letters were found, written and made new. The export and the exported game still refuse a folder
  of more than 110 (`IsTooLong`).
- Known limit: an exported game runs only on the kind of system that it was exported on.

## The game in the Discord status

On computers, Discord can show the game that is played (`src/citra_qt/discord_presence.cpp`): "Fusion3DS", the name
of the game, how long it has run, "Recompiled" while its recompiled code runs, and a button "Get Fusion3DS" to the
website. In the game list it says "Choosing a game".

- The name is the long one if it contains the short one, because the short one of A Link Between Worlds is only "The
  Legend of Zelda". Homebrew has a description there.
- It is on by default, and off with *Emulation > Configure > General > Network > Discord*. An exported game takes the
  setting along.
- The program only talks to the Discord app on the same computer, through its pipe or socket `discord-ipc-0` to `9`.
  Without the app it looks again every 30 seconds.
- The ID of our application at Discord is `FUSION3DS_DISCORD_ID` in CMake. It is public. A program made from this
  source under another name needs one of its own. With an empty ID the setting is hidden and nothing is sent. The
  picture there has the name `logo`.
- The old library `externals/discord-rpc` is not used. It downloaded another one while it was built.
- Tried on Linux with a program that answers like Discord: both kinds of status, an answer in two pieces, a ping,
  Discord ending and starting again, and the setting. With the real Discord on Windows 10: the game list, a game, its
  end, the setting off and on, and closing the program.

## Updates

Fusion3DS updates itself with one click on Windows, Linux and Mac. `src/fusion/update` does the work, without
Qt, and `update.h` is all that the window needs. Whatever goes wrong until the last file is in its place, the old
version comes back complete.

**What is trusted**

- Only https with checked certificates. The list comes from `api.github.com/repos/LinkFarore/Fusion3DS/releases`,
  the file from exactly `github.com/LinkFarore/Fusion3DS/releases/download/TAG/NAME`. Redirects are looked at
  before they are followed: only to `github.com` and `*.githubusercontent.com`, for the list also `api.github.com`.
- The list gives each file a size and a SHA-256 (`digest`). Without them, or with another name than our downloads
  have, a new version is still offered, but only as a page. The file is checked after the download and again
  before it is unpacked.
- A tag with a `-`, such as `0.4.0-beta1`, counts as unfinished even if the box "pre-release" on GitHub was
  forgotten. So a finished version must not have one.
- Windows gets the roots of GitHub's certificates from us (`roots.h`), beside those of its own store, where they can
  be missing on a fresh PC.
- Nothing about the player is sent. On Linux and Mac a proxy in `https_proxy` or `HTTPS_PROXY` is used, as
  `http://host:port` without a password.
- A program that does not come from one of our downloads is never replaced. A folder on Windows has to have
  `recompiler/3dsrecomp.exe`, `licences` and `plugins/platforms/qwindows.dll`, an AppImage has to run from its own
  mount, an app has to have the licences in it. A copy that was built by hand has none.

**What happens to the files**

- Windows: the zip file is unpacked to `update.tmp` in the program's folder. Then each old file is moved to
  `update.tmp/old` and the new one to its place, because a program that runs can be moved but not overwritten.
  Files that did not change stay. `fusion3ds.exe` comes last. Old files in `licences`, `plugins` and
  `recompiler/compiler` go too, everything else in the folder stays, and a package with anything in `user` is refused.
- If a file cannot be moved within two seconds, all go back in reverse. `update.tmp/steps` lists them before the
  first one is moved. After a crash or a power cut the next start reads it and goes back. If somebody unpacked
  another version by hand in between, that one stays. If they cannot even go back, the page says so.
- If Windows does not let the new version start, the old program brings itself back and starts again.
- What that cannot save: a power cut in the moment when `fusion3ds.exe` itself is moved, or when Qt has a new
  version and only some of its files are exchanged. Then the program may not start. Copying
  the files of the download into the folder helps, and saves and settings are not touched.
- Linux: the new AppImage is written beside the old one, in a folder with `.update` at the end of its name, and
  takes its place in one step. It keeps the name and the rights, so shortcuts and Steam go on working. The old one
  stays in that folder until the new one has started, on drives that know hard links.
- Mac: `ditto` unpacks the app beside the old one, `codesign` checks it, and macOS exchanges both in one step. An
  app that needs a newer macOS is refused before that. On a drive that cannot exchange in one step there are two,
  and a power cut between them leaves the old app in `.Fusion3DS-update/old`. An app that macOS runs from a hidden
  copy (App Translocation) has to be moved to another folder first.
- The new version starts with the environment from before the AppImage, without open files of the old one. It
  removes what is left of the old version. If two copies of Fusion3DS are open, only one can update.

**Tried**

- `src/tests/fusion/update.cpp`: odd lists, addresses and packages; every byte of a small package damaged; a fault
  and an end of the program at each of 20 moves, also while going back; a killed process, a read-only folder, a
  drive that gets full. After each of them all files are the same as before, byte for byte. 36,000 packages with
  random damage, read with the address and undefined behavior sanitizers, showed no fault.
- On Linux, `tests "[.update]"` asked GitHub as version 0.1.0 and put the real 0.2.0 in the place of made-up
  programs, the Windows package too (143 files). `tests "[.update-self]"` did the whole way from the search for its
  own place to the start of the real 0.2.0, which opened its window.
- A server with a certificate of its own got no request.
- The exchange on a Mac ran on Linux with stand-ins for `ditto`, `codesign` and the exchange of macOS: a bad
  signature, the wrong processor, a drive without the exchange, and a fault while going back.

- On GitHub's Intel Mac (`mac.yml`, step "Update it"): the packed app of this version put the real 0.2.0 in its own
  place, and 0.2.0 was running afterwards.
- On a PC with Windows 10, with our download in a folder: 0.2.0 was fetched, checked, put in place and opened in 6 to
  12 seconds. The save, the save state, the note and the setting in the folder were still there. Folders with é,
  日本 and ü work. A folder without the right to write is refused and nothing changes. A Qt file that another program holds
  open ends in "cannot replace", with all files as before.
- There, the program was ended 40 times at a random moment of the exchange. 34 times the next start went back, byte for
  byte, and the update then worked. 6 times all of it had been done. In one of the 40 a file of Qt was missing and the
  program could not start by itself, which is the limit named above.

**Not tried:** a real power cut, a virus scanner that holds files (Defender did not get in the way), `Program Files`,
and whether macOS asks before an app in `/Applications` may exchange itself.

**Before a release**, check that the version before it can take the new downloads:
`FUSION3DS_UPDATE_FILE=Fusion3DS-0.4.0-windows-x64.zip tests "[.update]"`, with the tests of that older version. The
same works for the AppImage on Linux and for the zip files on a Mac. What it refuses, players could only get by hand.
`package-windows.py --before` with the last download looks for names that changed from a file to a folder, which the
old version could not exchange. A release that needs a newer system or C library than the last one gets another file
name, then older versions only offer its page. Start the packed download once on the oldest Windows that it is for: a
missing DLL shows only there, and nothing goes back by itself then.

**On a real computer:** put `tests` into an unpacked download in the place of `fusion3ds.exe` (`fusion3ds` on a Mac)
and start it with `"[.update-self]"`. It does everything that the button does and ends with the start of the new
version.

### The window on computers

The page (`src/citra_qt/update_dialog.*`) opens by itself when the check at the start has found something, or
with Help > "Check for updates...". It looks for a new version, offers it, downloads it with a bar, puts it in
place and closes the program on the usual way. The new version starts at the very end of `LaunchQtFrontend`, when
the window is gone and the settings are written. `ENABLE_QT_UPDATE_CHECKER` switches all of it. An older build
folder needs `src/citra_qt/citra_qt_autogen/timestamp` removed after a change of it.

- "Update now" is off while a game runs, is recompiled, installed or converted, and a sentence says why. This is
  asked again after the download.
- An offer that came by itself starts with "Later" chosen, so that a key pressed for something else does not start
  an update. The ring around it shows at once, because "Update now" has the color.
- "Cancel" ends the page at once. Nothing stops the replacing, which takes a moment. If the whole program is closed
  meanwhile, it ends after that and does not start again.
- A game that was opened from outside meanwhile waits behind the page. After an update it does not start by itself,
  and neither does a game that the old version was started with.
- If the program is closed while the server says nothing, its window goes at once, and the program itself up to
  20 seconds later: 5 seconds for each address of a server (GitHub's file servers have four), then 15 for each sign
  of life. There is no limit for the whole, so a server that sends a byte now and then can hold it longer.
- A copy that cannot replace itself says why and has a button for the page with the downloads.
- Without an answer at the start nobody is told. Whoever asked in the menu gets the reason and "Try again".

**Tried**

- `fusion_start_preview` goes through all of it with a made-up GitHub (`--cases update-menu,update-closed` and so on):
  every problem, closing the program in each state, a game before, during and after, a made-up controller. The case
  `update-pictures` saves the page in three themes and at 1280x720, 900x600 and 480x320, also looked at with 150 %.
- On Linux without a graphics card, a build called 0.1.9 inside a made-up AppImage offered the real 0.2.0, downloaded
  it, replaced the file and started it, also after a start with a game. "Cancel" in a real download left nothing
  behind. With a server that says nothing, the program ended 11 seconds after its window. Without the AppImage it
  offered the downloads. "Update now" in two windows at the same moment: one was updated, the other said that the
  files are in use, and "Try again" worked there afterwards.
- A download packed like a release, but called 0.1.9, in a container with Ubuntu 26.04 and a folder with a space in its
  name: "Update now" fetched the public 0.2.0, and 0.2.0 opened by itself. The file was the public one byte for byte,
  and a note, the log and a changed setting were still there.

- On a PC with Windows 10, a download packed like a release but called 0.1.9: "Update now" closed the window after about
  5 seconds, 0.2.0 opened by itself, and all 143 files, a save and a setting were right. Also "Cancel" at five moments,
  the X at three, the same copy open twice, a game before and during it, a game that is recompiled, a folder without
  the right to write, no internet, 640x480 and 150 %. If Windows does not start the new version, the page says so and
  0.1.9 comes back complete. Neither Defender nor SmartScreen said anything.

In a folder with a path of more than about 215 letters, Fusion3DS does not start on Windows at all, 0.2.0 neither. The
update itself works there.

**Not tried:** the window on a Mac, a real controller, and a drive with exFAT.

## Mac

Built on GitHub's Macs by `.github/workflows/mac.yml`, as one download for Intel and one for Apple chips.

- On an Intel Mac with macOS 26 the recompiler's tests and all 101 tests of the program pass. The packed app
  opens its window, the home screen looks right, and a tiny program starts with Vulkan (MoltenVK) and the JIT.
- GitHub's Macs are virtual. macOS answers no program there that asks for an icon, and the graphics chip
  lacks two things that MoltenVK uses, so `tools/packaging/start-mac.sh` goes around these. None of it is in the app.

Not tested: a real Mac, a real game, recompiling a game in the app, sound, controllers, and the version for
Apple chips beyond building it.

## Android

The app is Azahar's with the home screen in the launcher's themes, Fusion3DS's effects in the graphics
settings, and a Recompile button on each game's page. The recompiler and its C compiler are in the app
and run in the background, with a notification.

- Everything was tried without a phone: programs built for Android ran among the system files of
  Android 11 on a PC processor. There A Link Between Worlds was recompiled the way the app does it, in
  18 minutes on three cores, and played for 240 refreshes. Pictures and timing were the same as on
  Linux, with recompiled code and with the JIT. Its code took 0.2 s recompiled and 1.2 s with the JIT.
- A recompiled game gives the same results on an ARM processor (emulated by QEMU) as on a PC.
- OpenGL ES 3.2 in Mesa's software renderer: ambient occlusion, rim light and sun shadows give exactly
  the pictures of OpenGL. With widescreen, smooth models and three times the resolution, up to 2,800
  pixels of a window of 1280 by 900 differ a little.
- The home screen, a game's page, the theme picker and the settings were looked at in pictures that
  Robolectric made.

- `tools/checks/android_settings.py` finds settings that Android's default settings file lacks. The app
  stops at its start if there is one, so run it after adding a setting.
- Version 0.2.0 was installed over beta3 in Google's emulator with Android 11, on a PC processor. The settings
  of beta3 stayed, a look was chosen and saved, and encrypted and damaged files brought their messages. No
  game could be started there: the emulator runs out of memory, with beta3 too, or crashes with another driver.
- When Android had ended the app while the page System of the settings was open, the app crashed each time it
  came back, until it was closed. After a file that did not start, the buttons on the screen did nothing in the
  next game. Both were so in 0.1.0 and were found in BlueStacks.
- With Vulkan, each turn of the screen and each trip to the home screen left the old surface of the window
  behind, with its memory. It is freed now.
- The app draws in two windows. The second one is for another screen, and is there without one, too. Going to
  the home screen while a save state was being loaded took it away, and the app crashed (4 of 6 tries in
  BlueStacks, also so in 0.1.0). Loading waits for the windows now, and does without the second one if it does
  not come. Closing a game while a state loads, and a finger on the screen when a game ends, had faults of the
  same kind, found by reading the code. Then 15 trips home, 12 turns of the screen and 6 closed games while a
  state was being loaded all went well in BlueStacks with Mario Kart 7.
- Ended hard 28 times while a game ran, twice just as it saved the play times, the app kept the times of all
  games.
- After "Select User Folder" in the options, the next change of a setting wrote all settings of the folder
  before into the new one, over what was there. 0.2.0 has the same code. Now the app reads the settings of a folder
  when it is chosen. Tried in the emulator with two folders.
- Known limit: changes in the settings are saved when the player leaves them. If Android ends the app before
  that, they are lost.

On a Galaxy S21 Ultra with Android 14 the first two test builds closed at the start, or once a folder was
chosen. Both faults are fixed. The third got through the setup, but no game started, because the
libraries that open the graphics driver were not in the APK (`libhook_impl.so`, `libmain_hook.so`). Look for
them in `lib/arm64-v8a` of each APK.

The fourth plays Xenoblade Chronicles 3D there, with drops in fights; recompiling it failed on that
phone at first and worked later, with the app kept open. In BlueStacks with Android 13, on a PC processor, the same
version recompiled it in 4 minutes 33 seconds. Since then:

- A compiler that the system ended, as Android does when memory runs out, runs again on its own.
- What the recompiler said, with the free memory and storage, is in `fusion3ds_recompile.txt`, and
  Share Log sends it. The app's own log is replaced with each game.

Xenoblade's first fight drew 15 to 19 FPS in BlueStacks with the processor time left over on the PC. New
3DS games got the processor speed of the old 3DS, on every system. With twice that speed or more the
same fight held 30 FPS, and took about 6 ms for each refresh instead of 4. They now get the 804 MHz they
ask for, three times as much: the fight holds 30 FPS in BlueStacks (11 readings over 110 seconds). How a
phone copes with the extra work is not measured yet. The log says how fast the processor of a game runs, and
"CPU Clock Speed" at 33% gives such a game the old speed.

Before 0.3.0 a player reported that all games were very slow on a handheld with two screens. The code was
compared with Azahar's for that. Nothing was found that costs much while all effects are off. What was found:

- Smooth Motion went on in a game that was too slow for it, see "Pictures between the game's pictures".
- While a game was recompiled, up to one compiler for each core but one ran beside a game that was played.
  Now one runs while a game can be seen, and the others go on afterwards. All of it has the lowest priority
  (nice 19 and not 10, also on Linux and Mac), and the app says at the start of a game that it can be slower.
  In BlueStacks with four cores: Xenoblade was recompiled while Mario Kart 7 ran at 100 %, with 3.50 ms for each
  refresh and 3.4 without a recompile. One compiler a few seconds after the game began, also when the device was
  turned, and three again 4 seconds after the player left.
- After 3D had been turned on and off again, the depth stayed, and games went on drawing the top screen for
  each eye. That took 1.85 times as long in the test scene. In 0.2.0 it happened to a player who had moved the
  Depth slider and then played with 3D off.
- Share Log ended the app if one of the files could not be copied.
- Two starts of the app erased the log of the game played before, and players start it again to send that log. Now
  the log before stays until there is another one with a game in it, on every system. It also names the way each
  window shows its pictures, and on Android the size and the refresh rate of each display.
- With a second display of 1280x960 made up in BlueStacks, Mario Kart 7 ran at 100 %, with 3 to 3.5 ms of work for
  each refresh like without it. That says nothing about a real second panel or the driver of an Adreno chip. Set to
  OpenGL, which BlueStacks translates, 0.2.0 ran at 5 %.

The whole app has the look and the sounds of the chosen theme, and reads themes made for a 3DS, as on the
desktop. Folders, favorites and sorting of the desktop's home screen are still missing.

In BlueStacks every page, all 16 themes, themes from a 3DS, music and sounds, save states, Smooth Motion
(30 pictures a second became 60) and leaving and coming back were tried without a crash on Vulkan. Mario
Kart 7, Super Smash Bros. and Ocarina of Time 3D ran at full speed. On OpenGL ES a game's start closed
BlueStacks, because its compiler has no clip distances but does not say so. Games start there now and look
right, but at 0.4 to 7 FPS, so Vulkan is the one to use. How fast OpenGL ES is on a phone is not known.

Known: a game runs on while its menu is open, "Rotate Screen Upright" uses only part of the screen, and
Back from the cheats goes to the home screen.

Not tested: heat, controllers, other phones and tablets.

### What's New and the choice of the picture

After an update, "What's New" opens once in front of the games, with every release since the one the player
had. A tile in the options opens it again, then with all releases. It counts as seen once the player leaves it.
Who closes the whole app before that gets it again. A new player does not get it, nor does somebody who opens a
game from a shortcut or a file manager: they get it at the next plain start. "All Changes" at its end opens the
browser. A device without one shows the address.

"Original or Enhanced" is a page of the setup and a tile in the options. Original is what 0.2.0 had: 1x, and
the five effects off. Enhanced turns on Smooth Motion, Smooth Models, Ambient Occlusion, Rim Light and Sun
Shadows, the last three with Normal, and raises the resolution to 2x. A higher one stays, and so does "Auto".
Nobody gets Enhanced without choosing it. A folder that has other values already has a third card in the setup,
"Keep My Settings", which is marked.

- Only the values that differ are written to `config.ini`, all at once. Settings that a game has of its own
  stay. Enhanced also sets `antialiasing` to none there, because the light and shadow effects do not work with
  it. No page of the app shows that setting, but a folder from a computer may have it.
- `tools/checks/android_settings.py` compares both sets with the ones of the computer version.
- With Enhanced, a game that stays slow brings a message with a button that turns the five effects off for this
  game only. `src/fusion/presets/slow_game.*` decides what slow is, as on a computer. The message comes once for
  each start and twice for each game at most. It does not come while the game is paused, while its menu is open,
  during fast forward or while a game is being recompiled. It cannot tell whether the effects are to blame. The
  message says that they may be.
- `config.ini` and the settings of a game are written as a whole or not at all. Before, the app wrote into the
  old file, so a full storage could leave a damaged one or an empty one. If a page cannot save, it says so now.
  Known limit: where the app may use its folder only through the system's file picker, as the kind of build for
  Google Play, it still writes into the old file.
- The shared storage of Android 11 cuts a file off when there is room for a part of it, and reports that all was
  written. Reading the file back gave the whole of it, too, from memory. A damaged `config.ini` took the place
  of the old one in the emulator this way, and a save state could have. The memory is given up first now, and
  what is really there is compared.
- All of it was tried in Google's emulator with Android 11 on a PC processor: over 0.2.0, as a player from a
  beta, as a new player, with a folder that has settings of its own, and with a full storage. The pages were
  looked at upright, sideways, with text of 1.6 and 2 times the size, and in the themes White and Black. For
  the slow game, a build with the software renderer ran a small program of ours at 16% of full speed. The
  message came about a minute and a half after it was on the screen, and its button wrote the five settings
  for this game only.
- Known limits: the 2x of Enhanced is a guess, and nobody has measured a phone with it. The texts are in English
  in every language.

### The page of a game, from start to end

Read through in the code for 0.3.0, step by step. Every start of a game has a number
(`jni/game_runs.h`). Pausing and closing name it, so that a page that comes late cannot hit the next
game. The app's own thread must not wait for long, as the whole app stands still then.

| What happens | The app's thread | The thread of the game |
| --- | --- | --- |
| Start | Once the page is in front and has a surface: gives out the number, closes the game before, hands over the surface and starts the thread. Only the surface may have to wait, for a game or a save state that is just being loaded | Waits until the game before has ended, then for the surface, without a limit. It looks ten times a second whether it is still wanted. Then up to 2 s for the second surface |
| Home before there is a surface | Starts nothing. If the thread is there already, it goes on waiting | Waits until the player comes back, or closes the game |
| Home while the game loads | Marks the game as paused. Taking the surface away waits for the end of the load, but not for the shaders | Loads to the end and begins paused, without sound |
| Home while a save state loads | The same | Waits for the next surface, without a limit |
| Home or another app while the game runs | Pauses it, takes the surface away | Sleeps. If it had a question or an error to show, that waits for the page |
| Turning the device | The same as Home and coming back, on a new page with the same fragment. The screen cannot turn before the game has loaded | Sleeps until the new page is in front |
| Back | Opens and closes the menu. While the game loads: nothing | Goes on |
| Android destroys the page, but not the app ("Don't keep activities") | The new page knows the number from the old one, and takes over the game, its menu and a question that is open | Sleeps until then, without a limit |
| Android ends the app | The game is gone, with all that was not saved. The page starts it again, or the second one if two were opened on it | |
| Another game is opened from outside while one runs, loads or ends | The same as at every start. On the same page, or on a new one if something else was on top or another app opened it. The old page closes when the player comes back to it | The old one ends as after Close Game. If it is loading, it does that to the end first, as nothing can interrupt it. The new one waits for that |
| The same game is opened again | Goes on with it. If it is over by now, because of another game or an error, it starts again | Goes on |
| Close Game | Marks it as closed, wakes its thread and closes the page. Taking the surface away waits for a load that is under way | Writes a save state that was asked for, then shuts the console down |
| Close Game while a save state waits for a file that the game reads or writes | The same | Lets the game go on for that, without sound or pictures, for 5 s at the most. If it fails, a short message says so |
| Quick save, or Save State, while paused | Wakes the thread | Writes it and sleeps again. If it has to wait for a file, the game goes on for that long, without sound |
| Quick load, or Load State, while paused | Ends the pause | Loads it and goes on |
| The game ends by itself, or with an error | Closes the page or shows the error, at the latest when the page is in front again | Shuts the console down first |

`src/tests/core/savestate.cpp` and `src/tests/fusion/game_runs.cpp` run the thread's loop and the numbers.
The rest was tried in BlueStacks with Vulkan: 20 quick changes from one game to another, 12 closed games, 10 turns, 5 more
while a state loaded, "Don't keep activities", games opened from outside while another one ran or loaded, and saving
before Close Game. No crash, and no "isn't responding". Not tried on a phone.

- What was wrong in 0.2.0: a save state asked for in a pause was written when the game went on, and never
  if it was closed instead. Close Game right after Save State could lose it. After "Don't keep activities"
  the menu had no game, and a page that Android destroyed late closed the next one. A game that
  was closed or left while it loaded began all the same. A question that nobody could answer any more
  held up every game after it.
- Known limit: a save state after Close Game is written while the app already shows its list. If the app is
  ended hard in that moment, it is lost.
- Known limit: a game that the player had paused goes on after turning the device or coming back.
- `tools/checks/android_natives.py` compares the native functions in Kotlin with those in C++. The app builds
  without a word if they differ, and stops at the first call.

### Updates

The app has the rules of `src/fusion/update` a second time, in Kotlin (`features/updatechecker`): which
release counts, which addresses are allowed, and that size and SHA-256 must fit. `UpdaterTest` and its
neighbors test them without a device (`:app:testVanillaReleaseUnitTest`).

- The question comes at the start, once the list of games is in front. "Check for Updates" in the options,
  below "What's New", asks at any time. The settings can turn the question at the start off, and choose
  whether prereleases count.
- "Update Now" fetches the APK into `no_backup/update` of the app. It goes on in the background, when the device
  is turned and when Android takes the page away. After a break it goes on where it was, and a new try does so,
  too. The folder is removed when the player cancels, at each start, and by the new version.
- Then the APK must have the name of the app, a higher `versionCode` and the certificates of the installed app.
  Android asks the player, ends the app and replaces it. Nothing touches the installed app before that. It
  cannot open itself again, so the new version shows a notification that does.
- The first time, the player has to allow the app to install something. The page says so before, and goes on
  when the player comes back. Android 11 ends the app when it is allowed. The page comes back then, too, and
  uses the file that is there.
- "Update Now" is off while a game runs, is being recompiled or game content is being installed.
- A copy that is not signed with our key only gets the page with the downloads. `Updates.key` holds the
  SHA-256 of the certificate. **Every release must have it**: `apksigner verify --print-certs`. The
  `versionCode` is the time of the build, so after a hotfix of the older version build the current prerelease
  anew: it is offered to players with the hotfix, and refused if it is older. A build for
  Google Play has no button, no question and no permission for it.
- To try it: the build type `updateTest` is a release that asks a server on the computer in place of GitHub
  and takes its own key for ours. `tools/checks/update_server.py` is the server, and says how. No release has
  this door, because its code is only in `src/updateTest`.
- Tried in Google's emulator with Android 11 on a PC processor: updates from one version to the next, and the
  files of the app stayed. During the download: turning the device, "Don't keep activities", the home screen,
  Cancel, a connection that broke every 20 MB, a server that stopped, and a storage that became full. Also no
  permission, a refused installation, a game that is being recompiled, and text of 1.6 times the size. Refused
  as they must be: the real 0.2.0 (another key), an APK with a foreign key, the same version again, one changed
  byte, and an address that leads elsewhere.
  After the repairs of an independent look, once more: from the offer to the new version, with "Cancel" in view on a
  screen held sideways with text of 1.6 times the size, and after "No" to Android's question. Only the log changed.
- Tried with the real GitHub, without the app: the test `forReal` fetched the APK of 0.2.0 whole and from the
  middle, and its SHA-256 was right.
- Tried in BlueStacks on a PC: the whole way with 56 files, the theme, the list of games and the play time as before,
  and the recompiled game still used its code. A download that the server ended at 12 MB went on from there.
- "Cancel" at Android's question closes the page, and the next try downloads the file again.
- Not tried: any other version of Android, a phone, a television, the question while a game runs, too little storage
  on a real device, and an update from the real GitHub in the app. The last one needs two releases with this code.
- Known limits: newer versions of Android cut an app off from the network a while after the player has left it.
  The download waits then. The texts are in English in every language.

## Overlay layout

View > Screen Layout > **Overlay** fills the window with one screen and shows the other small on top of
it. Its place comes from "Small Screen Position" and its size from the large screen proportion. F12
hides and shows it, and can be bound to a controller button. "Swap Screens" makes the touch screen
the large one; clicks on the small top screen then do nothing.

On the computer, the small screen can be dragged with the mouse: by the bar that appears when the mouse
is near, or by a corner to change its size. At the left or right edge of the window it goes beside the
picture. A right click on the bar opens a menu. Every game remembers its own place
(`small_screen_place`; `src/fusion/screens/small_screen.h` explains the text). It cannot be dragged with
the software renderer, or while both eyes are shown side by side.

On Android, Overlay Options > Edit Layout moves the small screen, together with the buttons: a finger
drags it, or pulls a corner. Buttons that lie on it come first. "Reset Overlay" puts it back, and so
does another "Small Screen Position" or large screen proportion.

### The lower screen large

Holding C shows the whole lower screen in the middle, at 90 % of the window, over a darker picture. This
works in every layout except Separate Windows, and not in Cardboard VR or with the software renderer.
"Show Lower Screen Large" in the View menu opens it until it is closed, and both can be put on other keys
or on a controller. The game goes on. A touch ends when the screen comes or goes, and when the window
loses the focus. Screenshots and videos do not show it. If C already belongs to a button of the 3DS or
to another hotkey, that stays and the new one has no key.

On Android, a button on the screen does the same (Overlay Options > Toggle Controls > Lower Screen
Large; off at first), and a controller has one hotkey to hold it and one to open and close it.

### Pieces of a screen on the big picture

In the Overlay layout, parts of either screen can lie on the big picture, such as a map or a button of the
lower one. The setting `screen_pieces` has them for each game, and a game profile takes them along.
`src/fusion/screens/pieces.h` explains the text. On a computer, players make them in View > Screen
Workshop, while the game is paused: they draw a box on one of the screens and drag the piece into place. It
is kept for that game only and switches it to the Overlay layout. The window is
`src/citra_qt/screen_workshop.cpp`; its picture of both screens comes from the renderer as a screenshot
without the look (`FramebufferLayout::is_plain`), so it does not work with the software renderer.

- A piece has a place in the picture or in the window, a size, an opacity and a switch for taps. It keeps its
  place in windows of every shape. With an opacity of 0 it is only a place to tap.
- A tap reaches the game where the piece comes from. The finger can slide off the piece.
- A page is a set of pieces, with or without the whole small screen, and with the upper or the lower screen as
  the big one. The hotkey "Next Screen Page" goes to the next one (E, unless the
  player already uses that key). A right click on a piece opens a menu with this, the workshop and the
  ready-made pieces, also in full screen.
- A tap on a piece can lead to another page, once the finger is lifted. So "Items" in A Link Between Worlds
  brings the whole lower screen along. A place with an opacity of 0 can do that too, also one of the upper
  screen: a tap beside the large lower screen brings the small pieces back.
- Mario Kart 7, Xenoblade Chronicles 3D and A Link Between Worlds have ready-made pieces
  (`src/fusion/screens/ready_pieces.cpp`). Players are asked once, before such a game starts for the first
  time, and find them later in View > Screen Layout > Made for This Game and in the workshop. The answer "No"
  is kept as `screen_pieces=none` for that game.
- On Android, the ready-made pieces are in the menu of the game under Landscape Screen Layout, together with
  "Next Screen Page", which a controller has a hotkey for. The question at the start only comes when a
  controller is connected or the buttons on the screen are off, because those would lie on the pieces.
- Each piece is drawn as the whole screen at its size, and only the piece is let through. So it has the same
  pixels, filter and look as the whole screen has. This holds for the 3D modes too.
- F12 hides the pieces together with the small screen. They are gone while the lower screen is shown large.
- Not in held-upright Cardboard VR, in the portrait layouts of a phone, or with the software renderer. A video
  keeps the page with which it began. In a screenshot, pieces beside the picture lie on its edge.

### Measuring

```
fusion_headless game.cci --cpu recompiled --library 00040000000EC300.so --frames 9000 \
    --input buttons.txt --no-drawing --report result.json
```

`code_seconds` in the report is the time spent in the game's code, without the kernel calls it makes.
Run it with `--cpu jit` and `--cpu interpreter` to compare.
