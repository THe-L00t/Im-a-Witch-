# =========================================================== solids & cutting
SOLIDS = []
def obj_bm(name, bm, mat, loc=(0, 0, 0), rot=(0, 0, 0), scale=(1, 1, 1), smooth=False, solid=True):
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    if smooth: me.shade_smooth()
    o = bpy.data.objects.new(name, me); sc.collection.objects.link(o)
    o.location = loc; o.rotation_euler = rot; o.scale = scale; me.materials.append(mat)
    if solid: SOLIDS.append(o)
    return o
def box(name, mn_, mx_, mat, **kw):
    bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1)
    return obj_bm(name, bm, mat, loc=[(a + b) / 2 for a, b in zip(mn_, mx_)], scale=[b - a for a, b in zip(mn_, mx_)], **kw)
def obox(name, c, s, rot, mat, **kw):
    bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1); return obj_bm(name, bm, mat, loc=c, rot=rot, scale=s, **kw)
def cone(name, r1, r2, d, mat, loc, rot=(0, 0, 0), seg=16, smooth=True, **kw):
    bm = bmesh.new(); bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=seg, radius1=r1, radius2=r2, depth=d)
    return obj_bm(name, bm, mat, loc=loc, rot=rot, smooth=smooth, **kw)
def chisel_rock(name, r, mat, loc, flat=(1.2, 1.0, 0.65), cuts=5):
    bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=2, radius=r)
    for _ in range(cuts):
        nv = Vector((random.gauss(0, 1), random.gauss(0, 1), random.gauss(0, .6))).normalized()
        geom = bm.verts[:] + bm.edges[:] + bm.faces[:]
        res = bmesh.ops.bisect_plane(bm, geom=geom, plane_co=nv * r * random.uniform(0.55, 0.8), plane_no=nv, clear_outer=True)
        bmesh.ops.holes_fill(bm, edges=bm.edges[:], sides=0)
    return obj_bm(name, bm, mat, loc=loc, rot=(0, 0, random.uniform(0, 6.3)), scale=flat)

# ground + stream channel
ground = box('ground', (-H, -H, GB), (H, H, 0), MAT['ground']); SOLIDS.remove(ground)
chan = obox('chan', (1.75, -1.75, 0.25), (1.5, 12, 1.4), (0, 0, math.radians(-45)), MAT['ground']); SOLIDS.remove(chan)
md = ground.modifiers.new('ch', 'BOOLEAN'); md.operation = 'DIFFERENCE'; md.object = chan; md.solver = 'EXACT'
bpy.context.view_layer.update(); dg = bpy.context.evaluated_depsgraph_get()
me = bpy.data.meshes.new_from_object(ground.evaluated_get(dg)); ground.modifiers.remove(md); ground.data = me
me.materials.clear(); me.materials.append(MAT['ground']); bpy.data.objects.remove(chan)
obox('water', (1.75, -1.75, -0.265), (1.52, 12, 0.37), (0, 0, math.radians(-45)), MAT['water'])

# bank & scattered rocks (chiseled)
for i in range(16):
    t = random.uniform(-5, 5); sd = random.choice([-1, 1])
    chisel_rock(f'bank{i}', random.uniform(.12, .22), MAT['stone'], (1.75 + t / math.sqrt(2) + sd * .8 / math.sqrt(2), -1.75 + t / math.sqrt(2) - sd * .8 / math.sqrt(2), -0.03))
for i in range(18):
    sd = random.choice(['x+', 'x-', 'y+', 'y-']); t = random.uniform(-H + .3, H - .3); z = random.uniform(-2.2, -0.35)
    p = {'x+': (H, t, z), 'x-': (-H, t, z), 'y+': (t, H, z), 'y-': (t, -H, z)}[sd]
    chisel_rock(f'soil{i}', random.uniform(.14, .32), MAT['stone2'] if z < -1.6 else MAT['stone'], p)
# path slabs (irregular flat stones)
for i, (x, y) in enumerate(PATH):
    if in_stream(x, y, 1.3): continue
    bm = bmesh.new(); k = random.randint(7, 9); r = random.uniform(.24, .33)
    vs = [bm.verts.new((math.cos(a) * r * random.uniform(.8, 1.1), math.sin(a) * r * random.uniform(.8, 1.1), 0)) for a in np.linspace(0, 6.283, k, endpoint=False)]
    f = bm.faces.new(vs); ex = bmesh.ops.extrude_face_region(bm, geom=[f], use_keep_orig=True)
    for v in [e for e in ex['geom'] if isinstance(e, bmesh.types.BMVert)]: v.co.z += 0.07
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    obj_bm(f'path{i}', bm, MAT['path'], loc=(x, y + random.uniform(-.1, .1), -0.05), rot=(0, 0, random.uniform(0, 6.3)))
# bridge
BA = math.atan2(-0.14, 0.66); bc = Vector((2.75, -0.75, 0.04)); wd = Vector((math.cos(BA), math.sin(BA), 0))
for k in range(10): obox(f'plank{k}', bc + wd * (-1.0 + k * 0.222), (0.19, 0.85, 0.07), (0, 0, BA), MAT['wood'])
for sd in (-1, 1): obox(f'bbeam{sd}', bc + Vector((-wd.y, wd.x, 0)) * 0.4 * sd + Vector((0, 0, -0.06)), (2.3, 0.1, 0.1), (0, 0, BA), MAT['beam'])
# sign
box('signpost', (-2.75, 1.75, -0.1), (-2.65, 1.85, 1.25), MAT['wood'])
obox('signb1', (-2.45, 1.8, 1.08), (0.6, 0.05, 0.16), (0, 0, math.radians(-10)), MAT['wood'])
obox('signb2', (-2.95, 1.8, 0.86), (0.55, 0.05, 0.15), (0, 0, math.radians(15)), MAT['wood'])
# cottage
box('wall', (X0, Y0, 0), (X1, Y1, ZT), MAT['wall']); box('plinth', (X0 - .05, Y0 - .05, -0.1), (X1 + .05, Y1 + .05, 0.25), MAT['stone2'])
BW = 0.13
for x in (X0, (X0 + X1) / 2, X1): box(f'bfv{x}', (x - BW / 2, Y0 - .06, 0.25), (x + BW / 2, Y0 + .02, ZT), MAT['beam'])
for z in (0.25, 1.2, ZT - .06): box(f'bfh{z}', (X0, Y0 - .06, z), (X1, Y0 + .02, z + BW), MAT['beam'])
for y in (Y0, 4.2, 5.4): box(f'bsv{y}', (X1 - .02, y - BW / 2, 0.25), (X1 + .06, y + BW / 2, ZT), MAT['beam'])
for z in (0.25, 1.2, ZT - .06): box(f'bsh{z}', (X1 - .02, Y0, z), (X1 + .06, Y1, z + BW), MAT['beam'])
box('door', (0.05, Y0 - .1, 0.25), (0.75, Y0 + .02, 1.55), MAT['wood'])
box('winglow', (X1 + .02, 4.55, 1.35), (X1 + .07, 5.1, 1.95), MAT['glass'])
box('winfh', (X1 + .03, 4.5, 1.62), (X1 + .1, 5.15, 1.68), MAT['beam']); box('winfv', (X1 + .03, 4.8, 1.3), (X1 + .1, 4.86, 2.0), MAT['beam'])
box('winsill', (X1 + .02, 4.45, 1.28), (X1 + .2, 5.2, 1.35), MAT['wood'])
RX = (X0 + X1) / 2; RZ = 3.45
bm = bmesh.new(); vs = [bm.verts.new(v) for v in [(X0, Y0, ZT), (X1, Y0, ZT), (RX, Y0, RZ), (X0, Y1, ZT), (X1, Y1, ZT), (RX, Y1, RZ)]]
for f in [(0, 1, 2), (5, 4, 3), (0, 3, 4, 1), (1, 4, 5, 2), (2, 5, 3, 0)]: bm.faces.new([vs[i] for i in f])
bmesh.ops.recalc_face_normals(bm, faces=bm.faces); obj_bm('gable', bm, MAT['wall'])
dx = (X1 - X0) / 2 + 0.35; dz = RZ - ZT + 0.28; slope = math.atan2(dz, dx); sl = math.hypot(dx, dz)
for sd in (-1, 1):
    cx = RX + sd * dx / 2; cz = RZ + 0.05 - dz / 2; rot = (0, sd * slope, 0)
    obox(f'roof{sd}', (cx, (Y0 + Y1) / 2, cz), (sl + 0.1, Y1 - Y0 + 0.6, 0.12), rot, MAT['roof'])
    nrm = Vector((sd * math.sin(slope), 0, math.cos(slope))); along = Vector((sd * math.cos(slope), 0, -math.sin(slope)))
    for r in range(6):
        c = Vector((cx, (Y0 + Y1) / 2, cz)) + along * (-sl / 2 + (r + .5) * sl / 6) + nrm * 0.085
        obox(f'sh{sd}_{r}', c, (sl / 6 * .92, Y1 - Y0 + 0.6, 0.05), rot, MAT['roof2' if r % 2 else 'roof'])
box('chimney', (0.9, 3.6, 2.6), (1.3, 4.0, 3.9), MAT['stone2'])
# fence
for i in range(6):
    x = -5.0 + i * 0.55; box(f'fp{i}', (x - .06, -1.66, -0.1), (x + .06, -1.54, 0.95), MAT['wood'])
box('fr1', (-5.2, -1.63, 0.6), (-2.2, -1.57, 0.7), MAT['wood']); box('fr2', (-5.2, -1.63, 0.28), (-2.2, -1.57, 0.38), MAT['wood'])
# mushrooms (stalk + lathe cap)
for i, (x, y) in enumerate([(-1.75, 1.55), (-1.55, 1.85), (-1.9, 1.85), (2.7, 1.0)]):
    cone(f'mst{i}', .045, .035, .22, MAT['blouse'], (x, y, .1), seg=12)
    cone(f'mcap{i}', .15, .03, .09, MAT['mcap'], (x, y, .24), seg=20)
print('T solids', round(time.time() - T0, 1))