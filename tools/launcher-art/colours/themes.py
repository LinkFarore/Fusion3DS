# Copyright 2026 Fusion3DS Project
# Licensed under GPLv3 or any later version
# Refer to the LICENSE.txt file included.

"""themes.py <launcher_themes folder>: writes the ten theme.json files."""
import json
import os
import sys

# ramps: dark, stops, light. "tile" ends in white, only the shades carry the colour.
T = {
    'red': dict(name='Red', key=0,
                home=[['#5e0718', 0], ['#c01a30', .32], ['#e2313d', .58], ['#f8625c', .82], ['#ffc4b4', 1]],
                details=[['#3f0414', 0], ['#a81229', .30], ['#dc2b3a', .58], ['#fb6a60', .84], ['#ffd6c8', 1]],
                tile=[['#4a0010', 0], ['#eaa29b', .45], ['#feefea', .72], ['#fffaf8', .90], ['#ffffff', 1]],
                deep='#6d0d1c', tint='#fff1ee', muted='#97434a', accent='#c8202f',
                cursor='#ffc21a', glow='#8a1206', button=['#ffd75a', '#ffb300'], button_text='#5a1200'),
    'orange': dict(name='Orange', key=2,
                   home=[['#8a2c00', 0], ['#dd5a06', .32], ['#f67c16', .58], ['#ffa646', .82], ['#ffe2b0', 1]],
                   details=[['#6b1f00', 0], ['#cc4a02', .30], ['#f27512', .58], ['#ffac50', .84], ['#ffe9c6', 1]],
                   tile=[['#5a1c00', 0], ['#f0b585', .45], ['#fef0e2', .72], ['#fffbf6', .90], ['#ffffff', 1]],
                   deep='#6e2a00', tint='#fff4e8', muted='#8f5227', accent='#b84500',
                   cursor='#0092b8', glow='#e2faff', button=['#8feaf8', '#2fc0de'], button_text='#043744'),
    'yellow': dict(name='Yellow', key=4,
                   home=[['#b85c00', 0], ['#eb9a00', .32], ['#fcbf12', .58], ['#ffd955', .82], ['#fff6c8', 1]],
                   details=[['#944200', 0], ['#dd8600', .30], ['#fab80c', .58], ['#ffdc60', .84], ['#fff8d6', 1]],
                   tile=[['#6a3400', 0], ['#efca80', .45], ['#fef6df', .72], ['#fffdf5', .90], ['#ffffff', 1]],
                   deep='#5b3a00', tint='#fffbea', muted='#80622a', accent='#8f5a00',
                   cursor='#e8472b', glow='#fff6d8', button=['#d63d1c', '#a82609'], button_text='#ffffff'),
    'green': dict(name='Green', key=5,
                  home=[['#0a4a2a', 0], ['#1d8f3f', .32], ['#3fb04a', .58], ['#83d267', .82], ['#e2f7b8', 1]],
                  details=[['#04341f', 0], ['#127a3a', .30], ['#37a94a', .58], ['#86d56c', .84], ['#ebfacb', 1]],
                  tile=[['#063018', 0], ['#a5d3aa', .45], ['#ecf8e9', .72], ['#fbfffa', .90], ['#ffffff', 1]],
                  deep='#0d4626', tint='#f2fbee', muted='#42704e', accent='#1a7d35',
                  cursor='#ff8f1a', glow='#fff3dc', button=['#ffd65c', '#ffb21a'], button_text='#4a2600'),
    'blue': dict(name='Blue', key=-3,
                 home=[['#0a2f7c', 0], ['#1668c8', .32], ['#2b8fe6', .58], ['#64bdf7', .82], ['#cdf3ff', 1]],
                 details=[['#071f5c', 0], ['#0f55b4', .30], ['#2486e2', .58], ['#69c3f8', .84], ['#dcf7ff', 1]],
                 tile=[['#06204e', 0], ['#9cc0e4', .45], ['#e7f3fd', .72], ['#f9fdff', .90], ['#ffffff', 1]],
                 deep='#0e3566', tint='#eef7ff', muted='#3f668f', accent='#0f68c4',
                 cursor='#ffb319', glow='#0a2f7c', button=['#ffd75a', '#ffb000'], button_text='#4a2800'),
    'violet': dict(name='Violet', key=-5,
                   home=[['#2c136e', 0], ['#6034ba', .32], ['#8052d8', .58], ['#a986ee', .82], ['#ecdcff', 1]],
                   details=[['#1d0a52', 0], ['#4f27a6', .30], ['#7748d2', .58], ['#ae8bf0', .84], ['#f2e6ff', 1]],
                   tile=[['#1c0a48', 0], ['#b8a5e2', .45], ['#f0eafb', .72], ['#fcfaff', .90], ['#ffffff', 1]],
                   deep='#36196e', tint='#f6f1ff', muted='#6b5497', accent='#6a3cc4',
                   cursor='#10c8b2', glow='#22085e', button=['#5ff0d2', '#16c4a8'], button_text='#06382f'),
    'pink': dict(name='Pink', key=3,
                 home=[['#9c1258', 0], ['#dc4a8c', .32], ['#f47aac', .58], ['#ffa9c8', .82], ['#ffe9ec', 1]],
                 details=[['#7c0c48', 0], ['#cc3a7e', .30], ['#f06ea4', .58], ['#ffafcb', .84], ['#fff0f0', 1]],
                 tile=[['#560630', 0], ['#f0aac8', .45], ['#feecf3', .72], ['#fffafb', .90], ['#ffffff', 1]],
                 deep='#6c1140', tint='#fff2f7', muted='#92506f', accent='#c02a70',
                 cursor='#1b8fe0', glow='#eaf8ff', button=['#1f75c4', '#0d4f96'], button_text='#ffffff'),
    'white': dict(name='White', key=1,
                  home=[['#a3b4bd', 0], ['#ccd7dd', .32], ['#e2e9ec', .58], ['#f3f6f8', .82], ['#ffffff', 1]],
                  details=[['#8b9ea9', 0], ['#bccad2', .30], ['#dde5e9', .58], ['#f3f7f8', .84], ['#ffffff', 1]],
                  tile=[['#3f525c', 0], ['#b9c7ce', .45], ['#eef2f4', .72], ['#fcfdfe', .90], ['#ffffff', 1]],
                  deep='#2f424c', tint='#ffffff', muted='#5a6f7a', accent='#067f90',
                  cursor='#00b3bd', glow='#d8ffff', button=['#08808f', '#035664'], button_text='#ffffff'),
    'grey': dict(name='Grey', key=-2,
                 home=[['#524d49', 0], ['#88827c', .32], ['#a59f98', .58], ['#c3bdb6', .82], ['#efebe5', 1]],
                 details=[['#3d3834', 0], ['#77706a', .30], ['#9e9790', .58], ['#c6c0b8', .84], ['#f4f0ea', 1]],
                 tile=[['#24201d', 0], ['#b3ada7', .45], ['#ebe8e4', .72], ['#fbfaf8', .90], ['#ffffff', 1]],
                 deep='#38332f', tint='#f8f6f3', muted='#665e57', accent='#8f4a24',
                 cursor='#ff7a33', glow='#4a1c04', button=['#ff9d5e', '#f97a2c'], button_text='#3b1500'),
    'black': dict(name='Black', key=-6,
                  home=[['#020203', 0], ['#0c0d10', .32], ['#15171b', .58], ['#25282f', .82], ['#5b626f', 1]],
                  details=[['#000001', 0], ['#090a0c', .30], ['#15171b', .58], ['#2b2f37', .84], ['#717a89', 1]],
                  tile=[['#000000', 0], ['#121417', .45], ['#2a2e35', .72], ['#454b56', .88], ['#adb7c6', 1]],
                  deep='#e8ecf2', tint='#1b1e24', accent='#1a77b5', cursor='#35c4ff', glow='#0a5c86', button=['#1b76b4', '#0d5183']),
}


def theme(k, t):
    dark, white = k == 'black', k == 'white'
    j = {'name': t['name'], 'sounds': 'soft', 'key': t['key'], 'base': 'colours',
         'home_ramp': t['home'], 'details_ramp': t['details'], 'tile_ramp': t['tile']}
    if dark:
        j.update(panel='#ffffff0a', panel_border='#ffffff1c', slot='#ffffff0c', bar='#1c1f25e0', bar_text='#e4e9f0', text='#f2f5f9', text_shadow='#000000aa')
    elif white:
        j.update(panel='#ffffff66', panel_border='#ffffffd0', slot='#8fa3ae2e', bar='#ffffffcc', bar_text=t['deep'], text='#2f424c', text_shadow='#ffffffaa')
    else:
        j.update(panel=t['home'][3][0] + '7c', panel_border=t['home'][4][0] + 'a0', slot=t['home'][4][0] + '38', bar=t['tint'] + 'ee', bar_text=t['deep'])
        # White text only where it can be read; the light colours take their deep shade with a pale halo.
        light = k in ('red', 'violet')
        j.update(text='#ffffff' if light else t['deep'], text_shadow=t['home'][0][0] + 'c0' if light else t['home'][4][0] + 'c0')
    j.update(cursor=t['cursor'], cursor_glow=t['glow'], button=t['button'], button_text=t.get('button_text', '#ffffff'), button_border='#ffffff38' if dark else '#ffffffb0')
    if dark:
        j.update(back=['#343942', '#22262c'], back_text='#eef2f7', card='#22262df0', card_text='#eef2f7', card_muted='#98a3b2')
    else:
        j.update(back=['#ffffff', t['tint'] if not white else '#e3eaed'], back_text=t['deep'], card=(t['tint'] if not white else '#ffffff') + 'e8', card_text=t['deep'], card_muted=t['muted'])
    j['accent'] = t['accent']
    return j


if __name__ == '__main__':
    for k, t in T.items():
        d = os.path.join(sys.argv[1], k)
        os.makedirs(d, exist_ok=True)
        s = json.dumps(theme(k, t), indent=2)
        # one ramp stop per line reads better than one number per line
        import re
        s = re.sub(r'\[\s+"(#\w+)",\s+([\d.]+)\s+\]', r'["\1", \2]', s)
        s = re.sub(r'\[\s+"(#\w+)",\s+"(#\w+)"\s+\]', r'["\1", "\2"]', s)
        json.loads(s)
        open(os.path.join(d, 'theme.json'), 'w').write(s + '\n')
