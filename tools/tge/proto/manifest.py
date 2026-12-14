"""
Writes tge_files.h: the pictures of TGE (at the commit the builder knows)
that its level shows, by the Construct 3 object type the level names them
by (its "sid"): the type's name, its picture's file and SHA-256, and size.
Facts about that version of TGE, not its content: run again (and check the
builder's results) when moving the builder to another commit.

    TGE_DIR=path/to/doom_tge python3 proto/manifest.py > tge_files.h
"""
import glob, hashlib, json, os, sys

TGE = os.environ.get('TGE_DIR', 'doom_tge')
FACES = ('back', 'front', 'left', 'right', 'top', 'bottom')

types = {}
for f in glob.glob(TGE + '/objectTypes/**/*.json', recursive=True):
    j = json.load(open(f))
    types[j['sid']] = j

level = json.load(open(TGE + '/layouts/level.json'))
used = set()


def walk(layer):
    for i in layer.get('instances', []):
        p = i.get('properties', {})
        for k in FACES:
            if p.get('face-' + k) and p.get('object-' + k, -1) != -1:
                used.add(p['object-' + k])
    for s in layer.get('subLayers', []):
        walk(s)


for layer in level['layers']:
    walk(layer)
used |= {sid for sid, j in types.items() if j['name'] == 'Sky'}

rows = []
for sid in sorted(used, key=lambda s: types[s]['name'] if s in types else ''):
    j = types.get(sid)
    if not j:       # (a type since deleted: Construct draws nothing)
        print('note: no object type %d' % sid, file=sys.stderr)
        continue
    if j.get('plugin-id') not in ('TiledBg', 'NinePatch', 'Sprite'):
        print('note: %s is a %s' % (j['name'], j.get('plugin-id')), file=sys.stderr)
        continue
    name = j['name']
    if j.get('plugin-id') in ('TiledBg', 'NinePatch'):   # (one picture)
        kind, img, size = 'T', name.lower() + '.png', j['image']
    else:
        anim = j['animations']['items'][0]
        kind, img = 'S', '%s-%s-000.png' % (name.lower(), anim['name'].lower())
        size = anim['frames'][0]
    path = 'images/' + img
    sha = hashlib.sha256(open(TGE + '/' + path, 'rb').read()).hexdigest()
    rows.append('    { %dULL, "%s", \'%s\', "%s",\n      "%s", %d, %d },'
                % (sid, name, kind, path, sha, size['width'], size['height']))

print('''/*
 * tge_files.h - written by proto/manifest.py (don't edit): the pictures
 * TGE's level shows, by the object type that names them (its sid). T: a
 * tiled background (walls, floors), S: a sprite (the art, the objects).
 */
#ifndef TGE_FILES_H
#define TGE_FILES_H

typedef struct {
    unsigned long long sid;
    const char *name;
    char kind;
    const char *path, *sha256;
    int w, h;
} tge_type;

static const tge_type tge_types[] = {''')
print('\n'.join(rows))
print('''};

#define TGE_NTYPES ((int)(sizeof(tge_types) / sizeof(tge_types[0])))

#endif''')
