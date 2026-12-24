#!/usr/bin/env python3
"""Writes dist/Blu3_BurnItWithFire.esp (a light plugin) and its .seq: the quest behind the MCM, the two young spiders and how they fight."""
import os, struct
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'dist')
z = lambda s: s.encode() + b'\0'
w = lambda s: struct.pack('<H', len(s)) + s.encode()
sub = lambda t, d: t.encode() + struct.pack('<H', len(d)) + d
rec = lambda t, fid, d, fl=0: t.encode() + struct.pack('<IIIIHH', len(d), fl, fid, 0, 44, 0) + d
grp = lambda t, d: b'GRUP' + struct.pack('<I4sIIHH', len(d) + 24, t.encode(), 0, 0, 0, 0) + d
h = bytes.fromhex
OWN = 0x01000000
QUEST, YOUNG, SNOW, STYLE = OWN | 0x800, OWN | 0x801, OWN | 0x802, OWN | 0x803

# --- quest: laid out like SkyUI's own menu quest. Script with ModName and Pages, player alias that reloads it.
pages = ['General', 'Lurking', 'Combat', 'Outdoors', 'Spiderlings', 'Advanced']
props = w('ModName') + bytes([2, 1]) + w('Burn It With Fire')
props += w('Pages') + bytes([12, 1]) + struct.pack('<I', len(pages)) + b''.join(w(p) for p in pages)
vmad = struct.pack('<HHH', 5, 2, 1) + w('Blu3_BurnItWithFire_MCM') + bytes([0]) + struct.pack('<H', 2) + props
vmad += bytes([2]) + struct.pack('<H', 0) + w('')                      # no fragments
vmad += struct.pack('<H', 1) + struct.pack('<HhI', 0, 0, QUEST)       # one alias (0) of this quest
vmad += struct.pack('<HHH', 5, 2, 1) + w('SKI_PlayerLoadGameAlias') + bytes([0]) + struct.pack('<H', 0)
quest = sub('EDID', z('Blu3_BIWF_Menu')) + sub('VMAD', vmad) + sub('FULL', z('Burn It With Fire'))
quest += sub('DNAM', h('110100ff0000000000000000')) + sub('NEXT', b'') + sub('ANAM', struct.pack('<I', 1))
quest += sub('ALST', struct.pack('<I', 0)) + sub('ALID', z('PlayerAlias')) + sub('FNAM', struct.pack('<I', 0))
quest += sub('ALFR', struct.pack('<I', 0x14)) + sub('VTCK', struct.pack('<I', 0)) + sub('ALED', b'')

# --- young spiders: the game's small frostbite spider and its white cousin, level 1, no loot, do not respawn.
def spider(edid, snow):
    d = sub('EDID', z(edid)) + sub('OBND', h('d1ffbdff00002f0043005900'))
    d += sub('ACBS', h('100000000000000001000000000064002300000000000000'))
    for f in ('7f99020000000000', '1300000000000000', '93e8020000000000'):
        d += sub('SNAM', h(f))
    d += sub('VTCK', h('1df20100')) + sub('RNAM', h('f8310100'))
    if snow:
        d += sub('SPCT', h('01000000')) + sub('SPLO', h('bc0f0e00')) + sub('WNAM', h('0e8c0400'))
    d += sub('AIDT', h('0204320000010000000000000000000000000000')) + sub('KSIZ', h('01000000')) + sub('KWDA', h('5c8a0f00'))
    d += sub('CNAM', h('cb4c0400')) + sub('FULL', z('Frostbite Spiderling')) + sub('DATA', b'')
    d += sub('DNAM', h('0f' * 18 + '00' * 18 + '0f00' '0400' '1900' + '00' * 6 + '01000100'))
    d += sub('ZNAM', struct.pack('<I', STYLE)) + sub('NAM5', h('ff00')) + sub('NAM6', h('0000803f')) + sub('NAM7', h('0000a041')) + sub('NAM8', h('01000000'))
    d += sub('CSCR', h('338a0300')) + sub('DOFT', h('00390500')) + sub('DPLT', h('811e0200')) + sub('QNAM', h('8180003f8180003f8180003f'))
    return d

npcs = grp('NPC_', rec('NPC_', YOUNG, spider('Blu3_BIWF_Spiderling', False)) + rec('NPC_', SNOW, spider('Blu3_BIWF_SpiderlingSnow', True)))
# --- how the young fight: straight at it. No magic (so no spitting), no circling, backing off, waiting or strafing.
f = lambda *v: struct.pack('<%df' % len(v), *v)
style = sub('EDID', z('Blu3_BIWF_SpiderlingStyle')) + sub('CSGD', f(1, 0, 1, 10, 0, 0, 0, 10, 0, 0)) + sub('CSME', f(1, 1, 1, 0, 0, 0, 0))
style += sub('CSCR', f(0, 0, 0, 0)) + sub('CSLR', f(0)) + sub('CSFL', f(0.33, 1, 0.5, 0.5, 0.5)) + sub('DATA', struct.pack('<I', 0))
csty = grp('CSTY', rec('CSTY', STYLE, style))
qust = grp('QUST', rec('QUST', QUEST, quest))
head = sub('HEDR', struct.pack('<fII', 1.7, 7, 0x804)) + sub('CNAM', z('Blue')) + sub('MAST', z('Skyrim.esm')) + sub('DATA', b'\0' * 8)
open(os.path.join(out, 'Blu3_BurnItWithFire.esp'), 'wb').write(rec('TES4', 0, head, 0x200) + npcs + qust + csty)
os.makedirs(os.path.join(out, 'seq'), exist_ok=True)
open(os.path.join(out, 'seq', 'Blu3_BurnItWithFire.seq'), 'wb').write(struct.pack('<I', QUEST))
