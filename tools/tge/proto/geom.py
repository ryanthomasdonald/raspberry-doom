"""
TGE level -> rasterized DOOM-style cells (prototype, stage 1).

Each Shape3D box of the level (layers Floor, Walls, Ceiling, Doors, Secret,
and Ground boxes in Objects) is rasterized on a grid of RES TGE units.
Per cell: floor height, ceiling height (None: open to the sky), and which
box gives each (for textures). Cells without any floor are void.
"""
import json, math
import numpy as np
from PIL import Image, ImageDraw

import os
TGE = os.environ.get('TGE_DIR', 'doom_tge')     # a checkout of bobatealee/doom_tge
RES = 1.0           # TGE units per cell

LAYERS = ['Floor', 'Walls', 'Ceiling', 'Doors', 'Secret', 'Objects']


def find(l, name):
    if l.get('name') == name:
        return l
    for s in l.get('subLayers', []):
        r = find(s, name)
        if r:
            return r


class Box:
    def __init__(self, layer, inst, idx):
        w = inst['world']
        p = inst.get('properties', {})
        self.idx = idx
        self.layer = layer
        self.type = inst['type']
        self.tags = inst.get('tags', '')
        self.x, self.y = w['x'], w['y']
        self.w, self.h = w['width'], w['height']
        self.a = w.get('angle', 0.0)
        self.ox, self.oy = w.get('originX', 0), w.get('originY', 0)
        self.z0 = w.get('zElevation', 0.0)
        self.z1 = self.z0 + p.get('z-height', 0.0)
        self.faces = {k: p.get('object-' + k, -1) for k in
                      ('back', 'front', 'left', 'right', 'top', 'bottom')}
        self.show = {k: p.get('face-' + k, False) for k in self.faces}

    def corners(self):
        pts = [(-self.ox * self.w, -self.oy * self.h),
               ((1 - self.ox) * self.w, -self.oy * self.h),
               ((1 - self.ox) * self.w, (1 - self.oy) * self.h),
               (-self.ox * self.w, (1 - self.oy) * self.h)]
        c, s = math.cos(self.a), math.sin(self.a)
        return [(self.x + px * c - py * s, self.y + px * s + py * c) for px, py in pts]


def load_boxes():
    d = json.load(open(TGE + '/layouts/level.json'))
    boxes = []
    for layer in LAYERS:
        L = find(d['layers'][0], layer)
        for inst in L['instances']:
            if inst['type'] != 'Ground':
                continue
            boxes.append(Box(layer, inst, len(boxes)))
    player = None
    L = find(d['layers'][0], 'Objects')
    for inst in L['instances']:
        if inst['type'] == 'Player':
            player = inst['world']
    return boxes, player


def rasterize(boxes):
    xs = [x for b in boxes for x, _ in b.corners()]
    ys = [y for b in boxes for _, y in b.corners()]
    x0, y0 = math.floor(min(xs)) - 8, math.floor(min(ys)) - 8
    x1, y1 = math.ceil(max(xs)) + 8, math.ceil(max(ys)) + 8
    W, H = int((x1 - x0) / RES), int((y1 - y0) / RES)

    def mask(b):
        im = Image.new('1', (W, H), 0)
        ImageDraw.Draw(im).polygon([((x - x0) / RES - 0.5, (y - y0) / RES - 0.5)
                                    for x, y in b.corners()], fill=1)
        return np.array(im, dtype=bool)

    NEG = -1e9
    floor = np.full((H, W), NEG)
    ceil = np.full((H, W), 1e9)
    floorbox = np.full((H, W), -1, dtype=np.int32)
    ceilbox = np.full((H, W), -1, dtype=np.int32)
    masks = {}
    for b in boxes:
        masks[b.idx] = mask(b)
    # 1. floors (and ground objects)
    for b in boxes:
        if b.layer in ('Floor',) or (b.layer == 'Objects'):
            m = masks[b.idx] & (b.z1 > floor)
            floor[m] = b.z1
            floorbox[m] = b.idx
    # 2. walls: on the ground they raise the floor; floating ones are
    #    ceilings
    for b in sorted([b for b in boxes if b.layer == 'Walls'], key=lambda b: b.z0):
        m = masks[b.idx]
        ground = m & (b.z0 <= floor + 4)
        up = ground & (b.z1 > floor)
        floor[up] = b.z1
        floorbox[up] = b.idx
        hang = m & ~ground & (b.z0 < ceil)
        ceil[hang] = b.z0
        ceilbox[hang] = b.idx
    # 3. ceilings
    for b in boxes:
        if b.layer == 'Ceiling':
            m = masks[b.idx] & (b.z0 > floor + 1) & (b.z0 < ceil)
            ceil[m] = b.z0
            ceilbox[m] = b.idx
    # 4. doors: the boxes of one door share a tag (doorFirst, doorGift...);
    #    the secret walls have none (each is its own). A door's cells are
    #    a DOOM door: closed, opening up to the ceilings around it.
    door = np.zeros((H, W), dtype=np.int32)
    doors = {}
    for b in boxes:
        if b.layer not in ('Doors', 'Secret'):
            continue
        key = b.tags or ('secret%d' % b.idx)
        if key not in doors:
            doors[key] = dict(id=len(doors) + 1, secret=b.layer == 'Secret' or 'Secret' in key,
                              box=b.idx)
        door[masks[b.idx] & (floor > NEG)] = doors[key]['id']
    void = (floor == NEG)
    return dict(x0=x0, y0=y0, W=W, H=H, floor=floor, ceil=ceil, floorbox=floorbox,
                ceilbox=ceilbox, void=void, masks=masks, door=door, doors=doors)


if __name__ == '__main__':
    boxes, player = load_boxes()
    r = rasterize(boxes)
    f, c, v = r['floor'], r['ceil'], r['void']
    print('grid', r['W'], r['H'], 'boxes', len(boxes), 'player', player['x'], player['y'])
    sky = (c > 1e8) & ~v
    print('cells: void %d floor %d sky %d' % (v.sum(), (~v).sum(), sky.sum()))
    vals, counts = np.unique(f[~v], return_counts=True)
    print('floor heights', list(zip(vals.tolist(), counts.tolist()))[:30])
    vals, counts = np.unique(c[~v & ~sky], return_counts=True)
    print('ceil heights', list(zip(vals.tolist(), counts.tolist()))[:30])
    # picture: floor height as grey, void black, sky blue tint
    img = np.zeros((r['H'], r['W'], 3), dtype=np.uint8)
    fn = np.clip((f + 80) * 1.2, 0, 255)
    img[..., 0] = np.where(v, 0, fn)
    img[..., 1] = np.where(v, 0, fn)
    img[..., 2] = np.where(v, 0, np.where(sky, 255, fn))
    gap = (c - f)
    low = ~v & ~sky & (gap < 48)
    img[low] = [255, 80, 80]
    Image.fromarray(img).save('raster.png')
