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

### The application

- A game is recompiled from its page or its menu in the application list, with its installed update
  if it has one. The status bar tells what runs the game.
- When the recompiled code does not match, because an update was installed since, the game runs on
  the JIT until it is recompiled.
- Code that had to be interpreted is written down next to the library, and gets recompiled the next
  time.
- A Link Between Worlds ran at full speed to its title screen with OpenGL and Vulkan on an NVIDIA
  RTX 4070 Ti.

Not tested yet: long play, mods, and most games with OpenGL and Vulkan.

### Loading modules

The Pokémon games of the 3DS load parts of themselves, such as a battle, as modules, and tell the
processor about each word that they change. For each call the interpreter looked through all of its
decoded code, 16,384 places, so a recompiled game stood still for up to half a second when a battle began
or ended. Now the first call for a page removes all decoded code that starts in it, and the others have
nothing left to do. On a PC the longest system call of Ultra Sun went from 501 to 10 ms. Memory and
pictures stayed the same in six games. `src/tests/core/arm/fastinterp_cache.cpp` compares the cache with a
simple model over random changes.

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

### What is remembered for later versions

0.2.0 shows neither first steps nor news, but it writes down what a player has seen, because that cannot
be found out later. `src/fusion/news` decides it while the settings are read, `src/tests/fusion/news.cpp`
has a table of cases.

| Player | `setup_seen` | `news_seen` | What 0.3.0 can show |
| --- | --- | --- | --- |
| New with 0.2.0, also with settings from Azahar | false | 0.2 | The news of 0.3, with an offer of the first steps |
| Began with a beta, with 0.2.0 in between or not | true | 0.1 | The news of 0.2 and 0.3 |
| New with 0.3.0 | nothing stored | nothing stored | The first steps |

- Both are in the section `UI` of `qt-config.ini`. A player from a beta is known by the setting of the home
  screen, which every beta wrote and Azahar never does. Whoever brings settings over from Azahar must
  not add that key.
- A value that is missing or damaged is decided anew, so nobody gets the first steps twice for it. A value
  from a newer version stays.
- On Android `NewsSeen` is beside `FirstApplicationLaunch`, which has the part of `setup_seen`.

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
- Games move the depth of decals a little nearer. The depth is read as that of the things that are moved
  the least, mostly the ground, or the ground would be in its own shadow.
- There are no shadows in scenes with only one thing in them, when the camera cannot be found, with
  hardware anti-aliasing, without hardware shaders, and in 2D games.
- Checked with save states of 35 games on Vulkan, and 15 of them on OpenGL.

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
on. The button on the touch screen and the controller's hotkeys are the same as before. The app's Kotlin code
and resources build, but it was tried on no device yet.

Not measured: with Vulkan and vertical sync the picture may hold fast forward back to the refresh rate of the
monitor, so that 200% stay near 100% at 60 Hz.

## Save states

A state no longer holds the path of the user folder, which has the name of the player's account in it. It
also goes on in the right place when the user folder has moved since. States made by the same build load as
before. A state of a small program was saved, its folder renamed and the state loaded: same pictures, and
nothing was written to the old place. `src/tests/core/file_sys/state_paths.cpp` tests the paths.

An Amiibo that was loaded from another folder is still in the state with its full path.
## Texture packs

`src/tests/video_core/custom_textures.cpp` shows made-up packs through the real texture cache, without a
game. `tests "[vulkan]"` runs it on a graphics card or on lavapipe.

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
- A damaged picture is left out, and the game's own is shown. PNG files were read safely before. For DDS and
  KTX files nothing looked whether the file is as long as its header says, and a file that was cut off was
  read past its end. Pictures over 16384 pixels, or larger than the graphics card takes, are left out too.
- KTX files with ASTC 6x6 or 8x6 blocks were read past their end even when they were fine.
- Known limit: on Android the damaged file is only named in the log.
- Known limit: smaller pictures that a pack with compressed files (DDS, KTX) lacks cannot be made, except on
  OpenGL with a filter.
- Known limit: pictures for the faces of cube maps, and for textures whose smallest level has 4 pixels, are
  cut to the size of the game's own.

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

## Encrypted files

A game or a CIA file that is still encrypted cannot be played or installed. The message says so, asks to dump
the file again from the player's own 3DS without encryption, and links to the help page. The list of games
says the same in place of the title. No tools or keys are named.

- Known limit: these texts are English in every language, as they are new. The two titles were kept, and are
  still translated.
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
  runs 1.6 times as fast: 119 to 187 % recompiled and 102 to 169 % with the JIT, with 0.003 readbacks for each
  refresh instead of 1.92 (i5-12600K, RTX 4070 Ti, Vulkan at 3x, middle of three runs with a trial version).
  Pictures and memory were the same as in 0.1.0 in 16 scenes from 15 games. The log says how many columns were
  copied without a readback.
- All parts of one picture that a game asks for are read back at once.
- When memory is used for a picture of another format whose rows have as many bytes, what was there is read
  back now. 0.1.0 took it for something else and did not load it, so a game could see an old picture there.
- **Costs:** a game that uses memory again like this and then draws over all of it waits where 0.1.0 did not,
  because the emulator cannot know that nothing of it is needed. The log marks these readbacks with "not in
  0.1.0". A game that copies a single column and then uses the whole picture still waits once, and what lies
  beside the column is loaded row by row, which takes one or two milliseconds more. If the column is in the
  middle of the rows it waits twice, and the column is then as sharp as on the console. None of the 16 scenes
  does any of this.
- **To compare:** start the program with the environment variable `FUSION3DS_WHOLE_COPIES=1` to get the way of
  0.1.0 back. The log says that it is set.
- **To try:** the environment variable `FUSION3DS_SKIP_OLD_FILLS=1` takes away the four waits for each refresh
  of Kid Icarus: Uprising. With a trial version none of 1,200 pictures in a row was different. It is off because
  it can show old parts of a picture in a game that draws over only a part of what was there, and whether Kid
  Icarus: Uprising ever does that is not known.
- Known limit, as in 0.1.0: when memory is used for a picture whose rows really have another length, what was
  there is not loaded. That costs no time, but a game that needs it sees an old picture. After a single column
  this can also happen where 0.1.0 was right, because 0.1.0 had already waited for the column (2 of 400 made-up
  runs, against 118 that were wrong in 0.1.0 and are right now).
- Parts of a picture that begin in the middle of a row are now written correctly. In 0.1.0 such a part, when
  it was longer than one row, was taken from the start of the row, so the game found it shifted. The same goes
  for parts of 24-bit pictures that begin or end inside a pixel. Only pictures whose rows are stored one after
  the other had the fault, and no game is known in which it showed.
  `src/tests/video_core/readbacks.cpp` tests this for all formats.
- The same file has tests that play made-up draws, fills and copies in any order and compare the memory with
  what plain copies give. They need a graphics card with Vulkan or lavapipe: `tests "[.vulkan]"`.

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
phone copes with the extra work is not measured yet.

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

## Overlay layout

View > Screen Layout > **Overlay** fills the window with one screen and shows the other small on top of
it. Its place comes from "Small Screen Position" and its size from the large screen proportion. F12
hides and shows it, and can be bound to a controller button. "Swap Screens" makes the touch screen
the large one; clicks on the small top screen then do nothing.

### Measuring

```
fusion_headless game.cci --cpu recompiled --library 00040000000EC300.so --frames 9000 \
    --input buttons.txt --no-drawing --report result.json
```

`code_seconds` in the report is the time spent in the game's code, without the kernel calls it makes.
Run it with `--cpu jit` and `--cpu interpreter` to compare.
