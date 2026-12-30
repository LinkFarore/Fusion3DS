# Drawing our own avatar parts

You draw parts of small cartoon heads (eyes, hair, noses ...) with Python. Every part has a number and a description in words. Your drawing should fit those words so well that somebody who knows the description recognises the part at once. How it looks in detail is up to you: this is OUR art, in our own hand.

## Rules that must not be broken
1. Work from a description in words. Do not use pictures, models or data of any existing avatar system, not from your computer, not from the internet and not redrawn from memory.
2. No names of companies, consoles or avatar brands in code, names or comments.

## How it works
    # art/eyes_a.py
    from registry import *
    @eye(5,'Wide awake')            # number, then a short name of your own (2 to 3 words, friendly, will be shown to players)
    def f(p): ...

Look at the result with `python3 kit/show.py eye 0-11 eyes_a.py` (kind, numbers, your files). It prints the path of a contact sheet; open that picture with the Read tool. Show at most 12 parts (hair: 6) on one sheet so that you see enough. The kit is in `kit` (`flat.py` pictures, `solid.py` heads, noses, hair, beards).

Work in rounds: draw a batch, look at the sheet, compare every single part with its words (name, all fields, above all "tells" and "not_like"), fix, look again. A part is done when a stranger could match it to its words among all others. Do not stop after one round. Share code between similar parts with helper functions, but every number needs its own visible character. Write compact code.

## Style
Friendly, clean and simple, like a well-made toy or a sticker: few, confident shapes, smooth curves, no texture, no sketchy lines. The parts are seen very small (an eye is often 10 to 20 pixels wide), so: thick enough lines, clear gaps, nothing thinner than about 4 of 100 units in eyes, brows and mouths.

## Flat pictures
Coordinates 0..100 for x (to the right) and y (down). `p` is a `Pen`:
- `p.oval(x,y,rx,ry,color,turn=0)`, `p.shape(points,color,soft=True)` filled area (soft = rounded through the points, soft=False = straight edges), `p.stroke(points,width or [widths along the line],color,soft=True)`, `p.rub(points)` erases, `p.inside(points)` keeps everything after it inside that area until `p.inside(None)`, `p.fade(x,y,rx,ry,color,strength)` a soft spot.
- Use only the colours named for each kind. They are placeholders: the game replaces them with the colours a player picks. A colour with a lower fourth value is see-through.
- Leave a margin of at least 3 on all sides, except where a half has to touch the middle line.

| kind | what you draw | colours |
|---|---|---|
| `eye` | ONE eye, the one on the LEFT of the picture: x=0 is the outer end (towards the ear), x=100 the inner end (towards the nose). The game mirrors it. It is shown a little flatter than you draw it (height x 0.93), so a round thing needs ry = 1.08 * rx. The eye should fill most of the width as its words say: large eyes about 80 wide, small ones 40. Keep it centred around (50,50). | BLACK, WHITE, IRIS (the eye colour), SHADOW (light blue lid colour) |
| `brow` | the brow on the LEFT of the picture, outer end at x=0. Height x 0.955. | SOLID |
| `mouth` | the whole mouth, centred at (50,50), not mirrored. Shown at 0.77 of the height, so make things taller than they should look. 100 is about 20 units wide; the head is 50 wide. | BLACK, LIP, DARKLIP, TOOTH (white, also for teeth) |
| `mustache` | the LEFT half; x=100 is the middle line (touch it), mirrored by the game. Shown half as wide as high, both halves together form a square. Look at the sheet on a head to see where nose and mouth are. | SOLID |
| `glasses` | the LEFT half; x=100 is the middle line. The eye behind sits at about x=53, y=50. Glasses are a flat sheet that stands a little in front of the face. | SOLID for a frame; (90,90,90,150) or similar for dark lenses |
| `mole` | the round spot, filling the picture | SOLID |
| `noseline` | the dark line that belongs to a nose, on a square of 16 x 16 units that lies flat ON THE FACE, BEHIND the solid nose: whatever the solid nose covers is hidden. So the line runs beside, around or under the nose like a drawn shadow. x=50 is the middle, y=50 the place of the nose (see below), 6.25 = 1 unit | SOLID (always shown black) |
| `makeup` | the whole face from the front, see "face square" | any real colours, with see-through values |
| `wrinkle` | the whole face, see "face square" | (0,0,0,130) or similar: the game shows black at this strength. Lines 2 to 2.6 wide |
| `stubble` | the whole face; a shaved beard shadow | (255,255,255,70..130): shown in the beard colour at this strength |

**Face square** (0..100, whole face from the front): head from x=8 to 92 at eye height, crown y=10, brows y=43, eyes y=51 (middles at x=31 and x=69, each about 25 wide), nose tip y=61, mouth y=73 (x 36 to 64), chin y=90, jaw corners about x=22 and 78 at y=80. The middle is x=50. The game uses the RIGHT half only and mirrors it, so everything is the same on both sides.

## Solid parts
Units: the head is 50 wide, chin at y=2, crown at y=50 (at the very end everything except balls is made 1.28 times taller, so that a head is clearly taller than wide; the sheets show the finished look), x to the right of the picture, y up, z towards the viewer. The middle of the face at nose height is at about z=22.

**Heights scale** used for hair, beards and jaws: 0 chin, 21 mouth, 37 nose, 50 eyes, 60 brows, 75 usual hairline, 100 crown; ears are never drawn, but as a guide: earlobe 38, middle 47, top 56; below the chin: -10 neck, -25 shoulders, -60 chest.
**Directions**: 0 = middle of the face, -90 = the ear on the LEFT of the picture, 90 = the ear on the RIGHT of the picture, -180 and 180 = back. The eyes are at about -30 and 30, the outer end of the eyes at about -45 and 45, the outline of the face seen from the front at about -80 and 80.

`@face(n,name)` returns `Head(jaw=(a,b,c,d), floor=f, chin=e)`: half widths of the face at the heights 40, 28, 16 and 6 (25 = as wide as the skull; default (24.3,22.3,18.6,13.2)), floor 0 = pointed bottom .. 1 = flat bottom, chin = how far the chin sticks out to the front (0 to 2). `long=1.06` makes this head a little taller than the usual one, `long=.95` shorter; eyes, nose and hair move along. Everything above the eyes is the same for all heads. Subclass `Head` and override `section(y)` if you need more, but keep it unchanged for heights of 52 and more, and keep every half width between 6 and 25.5.

`@nose_(n,name)` returns a `Mesh`, usually `nose(rows, sides=7)`: rows from top to bottom of (y, half width, how far it sticks out), first and last row with 0 for the last value. y=0 is the place of the nose; noses are shown 1.35 times bigger than drawn; the mouth line is at about y=-7 and the eyes are at y=+6. Usual half widths 1.2 to 4.5, sticking out 1.5 to 5. At most 120 points. `ball(centre,r,...)` and `+` join meshes. The solid nose has skin colour and is hard to see from the front, so the `@noseline(n,name)` of the same number carries much of the look. Every nose needs both.

`@beard_(n,name)` returns `beard(top, bottom, thick)`: see `solid.py`. At most 250 points.

`@hair(n,name)` returns a `Hair`. This is a cap of hair around the head that ends along a line you give:

    Hair(edge=[(direction,height),...], thick=4, puffs=[(direction,height,size,amount)], waves=(count,depth,turn), hang=1., soft=False)

- `edge` runs once around the head from (-180,h) to (180,h). In front it is the lower edge of the fringe (60 = down to the brows, 75 = usual hairline, 85 = high forehead), at the sides the end of the side hair, at the back the end of the back hair. Two points at nearly the same direction make a step: `(-62,-20),(-60,58)` = long side hair right next to a fringe. Zigzag points make teeth. `soft=True` rounds everything.
- What is open: between directions of about -55 and 55 the face must stay free below the fringe. Side hair in front of the ears lies at about +-65 to +-85.
- `thick`: number or dict(top=,front=,sides=,back=). 2 flat to the head, 4 normal, 7 big, 10 huge.
- `puffs` make it bulge or, with a negative amount, dent (a parting: a few dents in a row along the line of the parting). `waves` make ridges (thick strands, curls, braids).
- `hang` below 1 lets long hair fall closer to the neck, above 1 flares it out.
- Methods that add things: `h.bun(direction,height,radius)`, `h.tube(path,radii)` for tails, braids and strands along points in space, `h.lock(d0,h0,d1,h1,width)` a flat pointed strand lying on hair or face, `h.spike(direction,height,length,width,lean)` a tuft, `h.add(mesh)` anything else. `h.extra(mesh)` for things that are NOT hair (hats, hair ties): the game paints them in the player's favourite colour. `h.extra(mesh, tint=...)`: 1 = the full colour, .5 = a dark shade of it; one number, or one for each point of the mesh, for ribs, seams, knitting and stripes.
- Hair that is seen from the inside (below the ears, behind the cheeks) is made by the kit: it takes every triangle that your mesh has both ways round and gives it dark points of its own. These need room too: when you are over the limit, the kit asks your `mesh(limit)` for fewer points, so a mesh must really get by with fewer when `limit` is smaller. Aim at 200 points or fewer for long hair.
- Stay between about 115 and 150 points. All hair has to be made small for games, to about 130 points each, and hair that starts with more loses its shape there.
- **At most 250 points** together (the contact sheet shows the count; `extra` parts have their own 250). The cap makes itself as fine as the rest allows, so 100 to 130 points for all added things is the most you should spend. `ball` has parameters n and m, `tube` has sides (5 is enough).
- Look at all four views on the sheet: front, half side, side, back. No holes, nothing floating beside the head, no hair cutting through the face, no skin showing through the hair. The words were written from a front view, so the front decides; the back is yours to finish sensibly.
- Hairstyles that share the same body (the words name such pairs) should use one helper with a different fringe.

## Seeing it as players do
- `show.py` shows make-up, wrinkles, shaved beards, eyes, brows and mouths with as few pixels as games have (half a face is 32 x 64 pixels, an eye, a brow or a mouth 32 x 64). TOO CLOSE TO THE EDGE means that games would draw the outermost pixels out into a streak: keep at least 6 of 100 free at the left and right, 3 at the top and bottom.
- `python3 kit/final.py 33,34 hair_1a.py` shows hairstyles after they were made smaller by a program, because all 132 share little room: front, both half sides, back. "difference" says how much was lost: below 60 is fine, above 90 means that the shape is too rich or has thin points. This is what players see, so the last look at every hairstyle has to be this one. It takes about 5 seconds for each.
- Points thinner than about 1.5 units turn into needles or crumbs. End locks, braids and strands bluntly, at least 1.5 to 2 units wide close to the tip.
- The faces of players also have wide heads (numbers 3 and 5): hair beside the face should start a little further onto the face, so that no gap opens there. `show.py` uses head 0.
