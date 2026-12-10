# =========================================================== witch stand-in
wx, wy = 0.35, -0.55; facing = math.radians(45)
def W(dx, dy, dz):
    v = Matrix.Rotation(facing, 3, 'Z') @ Vector((dx, dy, dz)); return (wx + v.x, wy + v.y, v.z)
def limb(name, p1, p2, r1, r2, mat, seg=12):
    p1, p2 = Vector(p1), Vector(p2); v = p2 - p1
    o = cone(name, r1, r2, v.length, mat, (p1 + p2) / 2, seg=seg, solid=False); o.rotation_euler = v.to_track_quat('Z', 'Y').to_euler(); return o
def sph(name, r, mat, loc, scale=(1, 1, 1), sub=3):
    bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=sub, radius=r); return obj_bm(name, bm, mat, loc=loc, scale=scale, smooth=True, solid=False)
limb('w_legL', W(-.07, 0, 0), W(-.07, 0, .45), .045, .05, MAT['boots']); limb('w_legR', W(.07, 0, 0), W(.07, 0, .45), .045, .05, MAT['boots'])
cone('w_skirt', 0.30, 0.14, 0.45, MAT['blouse'], W(0, 0, .55), seg=24, solid=False)
cone('w_cloak', 0.36, 0.17, 0.62, MAT['cloak'], W(0, .03, .72), seg=28, solid=False)
cone('w_torso', 0.15, 0.12, 0.3, MAT['blouse'], W(0, -.02, .95), seg=16, solid=False)
sph('w_hood', 0.2, MAT['cloakin'], W(0, .08, 1.12), scale=(1.1, .8, .7)); sph('w_head', 0.17, MAT['skin'], W(0, 0, 1.22))
sph('w_hair', 0.185, MAT['hair'], W(0, .03, 1.25), scale=(1, 1, .95))
for s_ in (-1, 1): sph(f'w_eye{s_}', .026, MAT['eye'], W(s_ * .065, -.155, 1.22), scale=(1, .6, 1.3), sub=2)
for s_ in (-1, 1): limb(f'w_lock{s_}', W(s_ * .13, -.02, 1.22), W(s_ * .15, -.03, 1.0), .05, .02, MAT['hair'])
cone('w_brim', 0.46, 0.44, 0.025, MAT['hat'], W(0, 0, 1.36), seg=32, solid=False)
limb('w_c1', W(0, .02, 1.36), W(0, .07, 1.72), .2, .11, MAT['hat'], seg=20); limb('w_c2', W(0, .07, 1.72), W(0, .3, 1.88), .11, .015, MAT['hat'], seg=16)
cone('w_band', 0.205, 0.2, 0.07, MAT['band'], W(0, .02, 1.41), seg=20, solid=False)
for k in range(5): sph(f'w_fl{k}', .04, MAT['lav'], W(.17 + random.uniform(-.03, .03), -.08 + random.uniform(-.04, .04), 1.43), sub=1)
box('w_bag', W(.2, -.05, .5), W(.36, .1, .7), MAT['bag'], solid=False)
for s_ in (-1, 1): limb(f'w_arm{s_}', W(s_ * .17, 0, 1.0), W(s_ * .2, -.06, .72), .045, .04, MAT['cloak'])

# =========================================================== boolean clip of solids (exact caps)
cut = box('CUTTER', (-H, -H, GB - .05), (H, H, 40), CUTMAT); SOLIDS.remove(cut)
bpy.context.view_layer.update(); ncut = 0
for o in SOLIDS:
    bb = [o.matrix_world @ Vector(c) for c in o.bound_box]
    if all(-H <= v.x <= H and -H <= v.y <= H for v in bb): continue
    md = o.modifiers.new('clip', 'BOOLEAN'); md.operation = 'INTERSECT'; md.object = cut; md.solver = 'EXACT'
    md.material_mode = 'TRANSFER'
    if o.name.endswith('_wood'): md.use_self = True
    dg = bpy.context.evaluated_depsgraph_get(); dg.update()
    me = bpy.data.meshes.new_from_object(o.evaluated_get(dg)); o.modifiers.remove(md)
    own = o.data.materials[0]
    for i, m_ in enumerate(me.materials):
        if m_ is None or m_.name == 'CUT': me.materials[i] = MAT['woodcut'] if o.name.endswith('_wood') else own
    o.data = me; ncut += 1
    if len(me.polygons) == 0: bpy.data.objects.remove(o)
bpy.data.objects.remove(cut)
print('T cut', round(time.time() - T0, 1), 'cut', ncut)