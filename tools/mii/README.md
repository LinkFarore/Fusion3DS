# The parts of Mii faces

Games on the 3DS put the heads of Miis together from parts: 12 heads, 132 hairstyles, 62 eyes, 37 mouths and so on, 1,174 places in one file, `CFL_Res.dat` of the system title 0004009B00010202. A console brings that file with it. Fusion3DS brings its own, so that Miis have faces without anything from a console.

All parts are drawn for Fusion3DS by the programs in `art`. Nothing is taken over, traced or measured from the parts of a console. Each part was described in words first, and then drawn from the words alone, without the original at hand. Afterwards somebody else compared them with the original and wrote down, again in words, what looked wrong. That way a Mii stays recognizable, but every line is our own. If you change a part, please keep it that way: do not open Nintendo's files or pictures of them while you draw.

    pip install numpy pillow zstandard
    python3 make.py

draws everything and writes `src/fusion/mii/own_parts.zst`, which goes into the program. It needs a C++ compiler with OpenMP and takes about twenty minutes. `python3 make.py 5,44` draws only these hairstyles again.

| | |
|---|---|
| `art` | the drawings, one function for each part |
| `kit` | what they are drawn with, and programs that show them. How to draw: [DRAWING.md](DRAWING.md) |
| `small` | makes the drawings small enough and writes the file |
| `small/meshoptimizer` | from [meshoptimizer](https://github.com/zeux/meshoptimizer), v0.23, unchanged, MIT |

## Why they have to be small

Mario Kart 7 shows no heads if the file has 2.6 MB, and works with 1,083,400 bytes, the size on a console. So `small/hair.py` makes every hairstyle in many sizes: it leaves out what nobody can see, and points that change little, and looks at the result from many sides to tell how much is lost. `small/pack.py` then chooses the sizes of all hairstyles and pictures, so that the sum of what is lost is smallest.

`src/tests/fusion/mii.cpp` checks the file: that every part is there and can be read, and its size.
