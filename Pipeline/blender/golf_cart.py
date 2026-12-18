"""A generic two-seat electric golf cart for the drivable carts in the cart stalls (Structure D, buildings 12 and 13).

No make or model: an original shape at the usual size of a two-seat fleet cart, 92.5 in. long, 47.5 in. wide,
69 in. to the top of the roof, 65.5 in. wheelbase, 18 x 8.5-8 tires. White body, tan seat, black canopy.
Inches, x across (the driver sits on the left, +x: x is to the right of someone facing the front), y up from the ground, z forward (the front is +z).
blender -b -P golf_cart.py
"""
import sys, os, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lib2 import *

G = 'Site'
M.update(cart_body=((.94, .94, .92), .25, 0, 0), cart_seat=((.80, .70, .55), .55, 0, 0), cart_roof=((.12, .12, .13), .5, 0, 0),
         cart_frame=((.10, .10, .11), .6, .2, 0), cart_mat=((.14, .14, .15), .9, 0, 0), tire=((.06, .06, .06), .85, 0, 0),
         hub=((.75, .76, .77), .25, .8, 0), headlamp=((.92, .93, .90), .10, 0, 0), taillamp=((.62, .07, .06), .25, 0, 0))

W, L, H = 47.5, 92.5, 69.0
ZF, ZR = 32.75, -32.75          # axles: 65.5 in. wheelbase
TR, TW = 9.0, 8.0               # tire radius and width
XT = 18.0                       # wheel center off the middle


def wheel(z, side):
    xo, xi = side * (XT + TW / 2), side * (XT - TW / 2)
    cyl((xi, TR, z), (xo, TR, z), TR, 'tire', 28, bevel=1.2, name='tire')
    cyl((xo, TR, z), (xo + side * .4, TR, z), 4.6, 'hub', 20, name='hub')


reset()
for z in (ZF, ZR):
    for s in (-1, 1): wheel(z, s)

# frame and floorboard
box(-21, 9, -24, 21, 12, 27, 'cart_frame', .3, name='frame')
box(-20, 12, -3, 20, 12.4, 24, 'cart_mat', .1, name='floor mat')
# front cowl over the front wheels, and the panel between them
prism_yz([(20, 23), (20, 45), (23, 46.25), (28, 46), (31, 43), (33, 34), (34, 23)], -23.5, 23.5, 'cart_body', 'cowl', bevel=.8)
box(-13, 10, 24, 13, 20.5, 45.5, 'cart_body', .8, name='nose panel')
box(-22, 9, 44, 22, 13, 46.6, 'cart_frame', .6, name='front bumper')
# dash rising behind the cowl, steering column and wheel on the driver's side
box(-21, 20, 21, 21, 36, 25, 'cart_body', .8, name='dash')
cyl((9.5, 24, 22), (9.5, 39, 15), 1.0, 'cart_frame', 12, name='steering column')
c = np.array([9.5, 39.6, 14.7]); n = np.array([0, 15, -7.0]); n /= np.linalg.norm(n)
u = np.array([1.0, 0, 0]); w = np.cross(n, u)
tube([tuple(c + 7.2 * (math.cos(t) * u + math.sin(t) * w)) for t in np.linspace(0, 2 * math.pi, 33)], .55, 'cart_frame', name='steering wheel')
for t in (0, 2.1, 4.2): tube([tuple(c), tuple(c + 7.0 * (math.cos(t) * u + math.sin(t) * w))], .4, 'cart_frame', name='spoke')
# headlights and taillights
for s in (-1, 1):
    cyl((s * 14, 27, 45.3), (s * 14, 27, 46.7), 2.2, 'headlamp', 16, name='headlight')
    box(s * 15 - 2, 25, -46.4, s * 15 + 2, 28, -45.6, 'taillamp', .3, name='taillight')
# rear body over the rear wheels, and the panel between them
prism_yz([(20, -46.25), (20, -22), (33, -22), (33, -44), (31, -46.25)], -23.5, 23.5, 'cart_body', 'rear body', bevel=.8)
box(-13, 10, -45.5, 13, 20.5, -22, 'cart_body', .8, name='rear panel')
box(-22, 11, -46.6, 22, 17, -44, 'cart_frame', .6, name='rear bumper')
# bench seat
box(-21, 12.4, -22, 21, 28, -3, 'cart_body', .8, name='seat base')
box(-21, 28, -22, 21, 32.5, -2.5, 'cart_seat', 1.6, name='seat cushion')
prism_yz([(32, -23.5), (32, -19.5), (47, -21.5), (47, -25.5)], -21, 21, 'cart_seat', 'seat back', bevel=1.2)
# canopy: four posts and the roof
for s in (-1, 1):
    cyl((s * 21, 34, 23), (s * 21, 66, 17), .9, 'cart_frame', 12, name='front post')
    cyl((s * 21, 32, -26), (s * 21, 66, -27), .9, 'cart_frame', 12, name='rear post')
box(-23.75, 66, -33, 23.75, 69, 30, 'cart_roof', 1.0, name='roof')

save('golf_cart', W, H, L, G, note='Generic two-seat electric golf cart, typical fleet size (no make or model): drawn by eye, assumed.')
