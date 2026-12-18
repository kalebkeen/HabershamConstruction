"""In-unit devices that were plain boxes (Pipeline/finishout.py unit_devices() names them).

Wall models are in inches: x along the wall, y up, z out of the wall (the wall face is the back, z = 0); each is
saved centered so the record's center (t/2 out from the wall) lands in the middle of its depth.
Products follow the Phase 1 submittals (no Phase 2 device submittals), so all are marked assumed:
- Wall plates: Legrand Trademaster nylon, white (TP1W toggle, TP8W duplex, TP26W decorator for GFCI), 15 A devices.
- In-unit panels: Square D Homeline load center with a gray door; structured wiring (media) enclosure, white.
- AC disconnect at the air handler: non-fused pull-out, gray.
- Smoke alarm: BRK 9120B, 5.7 in. round, wire-in. Horn/strobe: red wall horn/strobe with a clear lens.
- Thermostat: Braeburn 5220, 5.11 W x 3.86 H x 1.42 D in., white with a blue backlit display.
- Air handler: Goodman AWUF multi-position, painted steel cabinet, upflow on its platform over the water heater.
- Dryer and bath fan wall caps: white louvered hood. Mirrors: frameless 1/4 in. plate glass on chrome J-clips.
blender -b -P devices.py
"""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib2 import *

G = 'Devices'
M.update(nylon=((.95, .95, .93), .38, 0, 0), dev=((.94, .94, .92), .32, 0, 0), slot=((.06, .06, .06), .9, 0, 0),
         btn_red=((.75, .12, .10), .4, 0, 0), btn_blk=((.10, .10, .10), .4, 0, 0), screw=((.80, .80, .78), .3, .8, 0),
         panelgray=((.62, .63, .63), .45, .3, 0), panelgray_d=((.42, .43, .44), .5, .3, 0), label=((.96, .96, .93), .6, 0, 0),
         hornred=((.72, .10, .09), .4, 0, 0), lens=((.95, .96, .97), .05, 0, 0), led_g=((.10, .85, .25), .3, 0, .6),
         display=((.30, .48, .62), .15, 0, .25), cabinet=((.86, .85, .80), .4, .2, 0), copper=((.72, .45, .28), .35, .8, 0),
         armaflex=((.08, .08, .08), .8, 0, 0), pvc=((.96, .96, .95), .4, 0, 0), mirror=((.86, .88, .89), .02, 1, 0), mirror_edge=((.55, .62, .60), .1, 0, 0))


def screw_head(x, y, z):
    cyl((x, y, z), (x, y, z + .06), .16, 'screw', 10, name='screw')


def plate(W, H, t=.10):
    """The nylon plate: a shallow rounded tray W x H, its face t in. off the wall."""
    bevel_box(-W / 2, 0, 0, W / 2, H, t, 'nylon', .06, 'plate')


def receptacle(y, z):
    """One 15 A duplex face at height y (its center), z = plate face."""
    bevel_box(-.68, y - .54, z - .02, .68, y + .54, z + .10, 'dev', .08, 'receptacle face')
    for x in (-.25, .25):
        h = .30 if x < 0 else .26
        box(x - .035, y + .02, z + .095, x + .035, y + .02 + h, z + .105, 'slot', 0, name='blade slot')
    cyl((0, y - .25, z + .10), (0, y - .25, z + .105), .10, 'slot', 10, name='ground hole')


def duplex():
    """TP8W duplex receptacle plate, 2.75 x 4.5 in."""
    plate(2.75, 4.5); receptacle(2.25 + .76, .10); receptacle(2.25 - .76, .10)
    screw_head(0, 2.25, .10)


def toggle():
    """TP1W toggle switch plate with the lever down (off)."""
    plate(2.75, 4.5)
    box(-.22, 2.25 - .48, .10, .22, 2.25 + .48, .11, 'slot', 0, name='toggle opening')
    cyl((0, 2.25, .10), (0, 2.25 - .45, .52), .14, 'dev', 10, r2=.12, name='toggle lever')
    for y in (2.25 + 1.2, 2.25 - 1.2): screw_head(0, y, .10)


def gfci():
    """TP26W decorator plate with a 15 A GFCI: two receptacles and the TEST / RESET buttons."""
    plate(2.75, 4.5)
    bevel_box(-.66, 2.25 - 1.31, .06, .66, 2.25 + 1.31, .20, 'dev', .05, 'GFCI face')
    for y in (2.25 + .78, 2.25 - .78):
        for x in (-.25, .25):
            h = .30 if x < 0 else .26
            box(x - .035, y - .12, .195, x + .035, y - .12 + h, .205, 'slot', 0, name='blade slot')
        cyl((0, y - .30, .195), (0, y - .30, .205), .09, 'slot', 10, name='ground hole')
    bevel_box(-.42, 2.25 + .06, .20, -.04, 2.25 + .26, .27, 'btn_blk', .03, 'TEST button')
    bevel_box(.04, 2.25 - .26, .20, .42, 2.25 - .06, .27, 'btn_red', .03, 'RESET button')
    for y in (2.25 + 1.95, 2.25 - 1.95): screw_head(0, y, .10)


def tv_plate():
    """Two-gang plate at the TV: a duplex receptacle and a coax and data jack."""
    W = 4.56; plate(W, 4.5)
    receptacle(2.25 + .76, .10); receptacle(2.25 - .76, .10)
    for k, a in enumerate((W / 2 - 1.15,)):
        bevel_box(a - .45, 2.25 - .95, .10, a + .45, 2.25 + .95, .16, 'dev', .04, 'jack strap')
        cyl((a, 2.25 + .45, .16), (a, 2.25 + .45, .42), .19, 'screw', 12, name='coax F connector')
        box(a - .24, 2.25 - .65, .16, a + .24, 2.25 - .25, .18, 'slot', 0, name='data jack')
    for x in (-W / 4 - .55, W / 4 + .55): pass


def inuse_cover():
    """Weatherproof while-in-use cover on a duplex, 2.75 x 4.5 x 2.0 in., gray plastic with a clear bubble lid."""
    bevel_box(-1.38, 0, 0, 1.38, 4.5, .35, 'panelgray', .1, 'base')
    bevel_box(-1.25, .25, .35, 1.25, 4.3, 1.95, 'lens', .35, 'bubble lid')
    for y in (4.1, .4): box(-1.0, y - .05, 1.9, 1.0, y + .05, 2.0, 'panelgray', 0, name='lid rib')
    bevel_box(-.3, 4.3, .2, .3, 4.5, 1.2, 'panelgray_d', .05, 'hinge')
    receptacle(2.25 + .76, .35); receptacle(2.25 - .76, .35)


def disconnect():
    """Non-fused pull-out AC disconnect, 5.1 x 8.7 x 2.75 in., gray."""
    bevel_box(-2.55, 0, 0, 2.55, 8.7, 2.6, 'panelgray', .2, 'enclosure')
    bevel_box(-2.3, 4.2, 2.6, 2.3, 8.4, 2.75, 'panelgray_d', .15, 'cover door')
    bevel_box(-1.2, 5.2, 2.75, 1.2, 7.4, 3.0, 'btn_blk', .1, 'pull-out handle')
    bevel_box(-1.6, 1.0, 2.6, 1.6, 2.6, 2.62, 'label', 0, 'label')
    for x in (-1.2, 1.2): cyl((x, 0, 1.3), (x, -.4, 1.3), .45, 'panelgray_d', 12, name='conduit hub')


def load_center():
    """Square D Homeline flush load center, trim and door 14.2 x 29.9 in."""
    W, H = 14.2, 29.9
    bevel_box(-W / 2, 0, 0, W / 2, H, .25, 'panelgray', .1, 'trim')
    bevel_box(-W / 2 + .9, .9, .25, W / 2 - .9, H - .9, .42, 'panelgray', .08, 'door')
    box(-W / 2 + .9, H / 2 - .02, .25, W / 2 - .9, H / 2 + .02, .42, 'panelgray_d', 0, name='door seam')
    bevel_box(W / 2 - 2.2, H / 2 - 1.3, .42, W / 2 - 1.6, H / 2 + 1.3, .55, 'panelgray_d', .1, 'latch')
    bevel_box(-W / 2 + 2.2, H - 6, .42, -W / 2 + 7, H - 3, .44, 'label', 0, 'circuit directory')
    for y in (1.6, H - 1.6):
        for x in (-W / 2 + 1.6, W / 2 - 1.6): screw_head(x, y, .22)


def media_panel():
    """Structured wiring enclosure, 7.5 x 24.4 in., white with vent slots."""
    W, H = 7.5, 24.4
    bevel_box(-W / 2, 0, 0, W / 2, H, .25, 'nylon', .08, 'trim')
    bevel_box(-W / 2 + .5, .5, .25, W / 2 - .5, H - .5, .45, 'nylon', .06, 'cover')
    for y in np.arange(2, H - 2, 1.2): box(-2.2, y, .45, 2.2, y + .3, .46, 'panelgray', 0, name='vent slot')


def smoke_alarm():
    """BRK 9120B on the ceiling: base plate at the top (y = 1.57), dome below."""
    lathe([(2.85, 1.57), (2.85, 1.35), (2.75, 1.1), (2.5, .7), (1.9, .25), (0, 0)], (0, 0, 0), 'nylon', 36, 'y', 'dome')
    for r in (1.25, 1.75, 2.25): lathe([(r + .12, .48), (r, .45)], (0, 0, 0), 'panelgray', 36, 'y', 'vent ring', cap0=False, cap1=False)
    cyl((1.0, .18, .6), (1.0, .14, .6), .08, 'led_g', 8, name='power LED')
    cyl((0, .02, 0), (0, -.06, 0), .75, 'nylon', 24, name='test button')


def horn_strobe():
    """Wall horn/strobe, 5.1 x 5.1 x 2.0 in., red, with a clear strobe lens over the horn grille."""
    bevel_box(-2.55, 0, 0, 2.55, 5.1, 1.7, 'hornred', .25, 'body')
    bevel_box(-1.6, 3.0, 1.7, 1.6, 4.5, 2.0, 'lens', .15, 'strobe lens')
    for x in np.arange(-1.5, 1.6, .5):
        for y in (1.1, 1.6, 2.1): cyl((x, y, 1.7), (x, y, 1.72), .12, 'slot', 8, name='horn grille hole')


def thermostat():
    """Braeburn 5220: 5.11 W x 3.86 H x 1.42 D in., white, display on the left and the SpeedBar on the right."""
    bevel_box(-2.555, 0, 0, 2.555, 3.86, .5, 'nylon', .2, 'sub-base')
    bevel_box(-2.4, .1, .5, 2.4, 3.76, 1.42, 'nylon', .35, 'body')
    bevel_box(-1.95, 1.25, 1.4, .55, 3.15, 1.44, 'display', .08, 'display')
    for k, y in enumerate((2.55, 1.8)): bevel_box(1.05, y - .3, 1.38, 1.85, y + .3, 1.5, 'nylon', .1, 'button ' + ('up' if k == 0 else 'down'))
    for x in (-1.6, -.6, .4, 1.4): bevel_box(x - .38, .45, 1.38, x + .38, .8, 1.46, 'panelgray', .05, 'mode button')


def air_handler(W, H, D):
    """Goodman AWUF multi-position air handler, upflow; access panels on the front (+z)."""
    bevel_box(-W / 2, 0, -D / 2, W / 2, H, D / 2, 'cabinet', .3, 'cabinet')
    for y0, y1 in ((1.0, H * .45), (H * .45 + .4, H - 1.0)):
        bevel_box(-W / 2 + .6, y0, D / 2, W / 2 - .6, y1, D / 2 + .15, 'cabinet', .12, 'access panel')
        for x in (-W / 2 + 1.4, W / 2 - 1.4):
            for y in (y0 + .9, y1 - .9): screw_head(x, y, D / 2 + .1)
    bevel_box(-W / 2 + 2, H * .45 - 4.5, D / 2 + .15, -W / 2 + 7, H * .45 - 1.5, D / 2 + .17, 'label', 0, 'rating plate')
    box(-W / 2 + .6, H * .45 + .05, D / 2 + .02, W / 2 - .6, H * .45 + .35, D / 2 + .22, 'panelgray_d', 0, name='panel seam')
    bevel_box(-W / 2, 1.0, -D / 2 + 2, -W / 2 - .8, 7, D / 2 - 2, 'panelgray_d', .1, 'filter door')
    # refrigerant line set and condensate drain on the right side
    tube([(W / 2, H * .32, 2), (W / 2 + 2, H * .32, 2), (W / 2 + 2.5, H - 2, 2)], .45, 'armaflex', 10, 'suction line (insulated)')
    tube([(W / 2, H * .32 - 1.4, -1), (W / 2 + 1.2, H * .32 - 1.4, -1), (W / 2 + 1.6, H - 2, -1)], .2, 'copper', 8, 'liquid line')
    tube([(W / 2, 3.0, D / 2 - 3), (W / 2 + 2.5, 3.0, D / 2 - 3), (W / 2 + 2.5, 0, D / 2 - 3)], .5, 'pvc', 10, 'condensate drain')
    bevel_box(-W / 2 + 1, H, -D / 2 + 1, W / 2 - 1, H + .01, D / 2 - 1, 'cabinet', 0, 'supply collar')


def wall_cap():
    """Dryer or bath fan wall cap on the siding: white louvered hood, 6.3 x 6.3 x 3.1 in."""
    bevel_box(-3.15, 0, 0, 3.15, 6.3, .3, 'pvc', .1, 'flange')
    prism_yz([(6.0, .3), (6.0, 3.1), (1.0, 3.1), (.6, .3)], -2.8, 2.8, 'pvc', 'hood')
    for k in range(3):
        y = 1.0 + k * .45; box(-2.6, y, .6, 2.6, y + .12, 2.9, 'panelgray_d', 0, name='louver')


def mirror(W, H):
    """Frameless 1/4 in. plate glass mirror on chrome J-clips; glass from z = .1 to .35."""
    bevel_box(-W / 2, 0, .1, W / 2, H, .35, 'mirror_edge', .12, 'glass edge')
    box(-W / 2 + .25, .25, .35, W / 2 - .25, H - .25, .36, 'mirror', 0, name='mirror face')
    for x in (-W / 3, W / 3):
        for y, s in ((0, -1), (H, 1)):
            box(x - .6, y - .2 if s < 0 else y - .3, 0, x + .6, y + .2 if s > 0 else y + .3, .5, 'chrome', 0, name='J-clip')


def camera():
    """Bullet security camera on a wall mount, 4.3 x 3.9 x 5.5 in.: base on the wall (z = 0), lens at +z."""
    cyl((0, 1.6, 0), (0, 1.6, .5), 1.6, 'nylon', 20, name='wall base')
    tube([(0, 1.6, .4), (0, 1.9, 1.4), (0, 2.3, 1.9)], .35, 'nylon', 10, 'arm')
    cyl((0, 2.4, 1.3), (0, 2.4, 5.2), 1.15, 'nylon', 24, name='body')
    box(-1.3, 3.4, 1.6, 1.3, 3.65, 5.5, 'nylon', .1, name='sun shield')
    cyl((0, 2.4, 5.2), (0, 2.4, 5.25), 1.0, 'slot', 24, name='front glass')
    cyl((0, 2.4, 5.25), (0, 2.4, 5.3), .38, 'lens', 16, name='lens')
    for a in range(8):
        x, y = .72 * np.cos(a * np.pi / 4), 2.4 + .72 * np.sin(a * np.pi / 4)
        cyl((x, y, 5.24), (x, y, 5.27), .09, 'btn_blk', 8, name='IR LED')


def run():
    t = 0; E = elements(); sizes = {}
    for e in E:
        f = e.get('fixture', '')
        if f.startswith('dev_'): sizes.setdefault(f, tuple(v / IN for v in e['size']))
    simple = dict(dev_duplex=(duplex, 'Duplex receptacle, Legrand Trademaster TP8W plate'),
                  dev_toggle=(toggle, 'Toggle switch, Legrand Trademaster TP1W plate'),
                  dev_gfci=(gfci, 'GFCI receptacle, Legrand Trademaster TP26W decorator plate'),
                  dev_tv=(tv_plate, 'TV location: duplex receptacle with coax and data jacks, two-gang plate'),
                  dev_inuse=(inuse_cover, 'Weatherproof while-in-use cover'),
                  dev_disconnect=(disconnect, 'AC disconnect, non-fused pull-out'),
                  dev_load_center=(load_center, 'Square D Homeline load center (Phase 1 submittal)'),
                  dev_media_panel=(media_panel, 'Structured wiring (media) enclosure'),
                  dev_smoke=(smoke_alarm, 'BRK 9120B smoke alarm (Phase 1 submittal)'),
                  dev_horn=(horn_strobe, 'Horn/strobe, red'),
                  dev_thermostat=(thermostat, 'Braeburn 5220 thermostat (Phase 1 submittal)'),
                  dev_wall_cap=(wall_cap, 'Dryer / bath fan wall cap'),
                  dev_camera=(camera, 'Bullet security camera, 4 MP, 2.8 mm lens (assumed, no submittal)'))
    for nm, (W, H, D) in sorted(sizes.items()):
        base = nm.split('__')[0]; reset()
        if base in simple: simple[base][0](); note = simple[base][1]
        elif base == 'dev_air_handler': air_handler(W, H, D); note = 'Goodman AWUF air handler (Phase 1 submittal)'
        elif base == 'dev_mirror': mirror(W, H); note = 'Frameless plate glass mirror on J-clips'
        else: continue
        lo, hi = bounds()
        if base == 'dev_smoke': shift(0, 0, 0)
        elif base == 'dev_air_handler': shift(0, 0, 0)
        else: shift(0, 0, -D / 2)      # back of the model on the wall, the record's center in the middle of its depth
        t += save(nm, W, H, D, G, note + '. Assumed: no Phase 2 submittal.', glass=(base == 'dev_inuse'), blend_name=base)
    print('DEVICES', t, 'triangles')


if __name__ == '__main__':
    run()
