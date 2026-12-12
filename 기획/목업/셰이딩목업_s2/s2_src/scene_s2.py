# 셰이딩 목업 s2 — 모델은 v3(모델링 목업) 그대로, 셰이딩만 회화풍 툰으로 (3단 부드러운 명암·색상 회전·환경색·붓결)
# 식물: 유럽참나무(잎 결각·가지끝 잎모임·낮은 분지), 초지 벼과 3종+이삭, 골풀, 데이지, 해어벨, 토끼풀, 미나리아재비
# 배치: 길(밟힘)→잔디형 짧은 풀·토끼풀·데이지 / 초지→긴 풀·이삭·해어벨(건조)·미나리아재비(습윤) / 참나무 그늘→성긴 풀·낙엽 / 개울가→골풀
import sys, os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy, bmesh, math, random, time
for o in list(bpy.data.objects): bpy.data.objects.remove(o)
from lib4 import *
from mathutils import noise as mn
import oak, grass, flowers as FL

ARGS = sys.argv[sys.argv.index('--') + 1:]
OUT = ARGS[0]; MODE = ARGS[1] if len(ARGS) > 1 else 'all'
os.makedirs(OUT, exist_ok=True)
random.seed(7); rng = np.random.default_rng(7)
H = 4.0; GB = -2.4; MG = H + 0.25
T0 = time.time(); sc = bpy.context.scene
G.objattr = lambda s, name: s.attr(name, 'OBJECT', 'Fac')
def tlog(*a): print('T', round(time.time() - T0, 1), *a, flush=True)

# ------------------------------------------------------------------ 배치 기준(생태 구역)
def in_stream(x, y, m=0.85): return abs((x - y) - 3.5) / math.sqrt(2) < m
def sdist(x, y): return np.abs((np.asarray(x) - np.asarray(y)) - 3.5) / math.sqrt(2)
PATH = [(-5 + i * 0.66, 0.9 - i * 0.14) for i in range(16)]
PA = np.array(PATH)
def path_d(x, y):
    x = np.atleast_1d(x); y = np.atleast_1d(y)
    return np.min(np.hypot(x[:, None] - PA[None, :, 0], y[:, None] - PA[None, :, 1]), 1)
X0, X1, Y0, Y1, ZT = -0.9, 1.9, 3.0, 6.6, 2.2
OAKS = [dict(pos=(-2.75, 1.15), H=6.6, CR=3.0, seed=3, trunk_h=1.6), dict(pos=(3.3, 1.95), H=4.6, CR=1.9, seed=8, trunk_h=1.25)]
ROCKS = []

def zones(x, y):
    x = np.atleast_1d(np.asarray(x, float)); y = np.atleast_1d(np.asarray(y, float))
    dp = path_d(x, y); sd = sdist(x, y)
    house = (x > X0 - 0.12) & (x < X1 + 0.12) & (y > Y0 - 0.12)
    bare = (dp < 0.26) | (sd < 0.8) | house
    lawn = np.clip(1 - (dp - 0.26) / 0.55, 0, 1)
    lawn = np.maximum(lawn, ((x > X0 - 0.6) & (x < X1 + 0.6) & (y > Y0 - 0.9)) * 0.8)       # 집 앞 마당
    shade = np.zeros_like(x)
    for O in OAKS:
        d = np.hypot(x - O['pos'][0], y - O['pos'][1]); shade = np.maximum(shade, np.clip(1 - d / (O['CR'] * 0.85), 0, 1))
    moist = np.clip(1 - (sd - 0.86) / 0.8, 0, 1)
    nz = np.array([mn.noise(Vector((a * 0.7, b * 0.7, 3.1))) for a, b in zip(x, y)])
    return dict(bare=bare, lawn=lawn, shade=shade, moist=moist, dp=dp, sd=sd, nz=nz)

# ------------------------------------------------------------------ 높이 지형
# 북서쪽 언덕(+0.85m), 남서 둔덕(+0.38m), 잔 기복(±0.1m), 개울 쪽으로 내려가는 둑, 개울 바닥 −0.5m, 집터 평탄(+0.22m)
WATER = -0.32; HPAD = 0.3
def _ss(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def hgt(x, y):
    x = np.atleast_1d(np.asarray(x, float)); y = np.atleast_1d(np.asarray(y, float))
    hill = 1.15 * np.exp(-((x + 3.6) ** 2 + (y - 3.4) ** 2) / (2 * 2.3 ** 2))
    knoll = 0.5 * np.exp(-((x + 2.1) ** 2 + (y + 2.6) ** 2) / (2 * 1.1 ** 2))
    nz = 0.14 * np.array([mn.noise(Vector((a * 0.5, b * 0.5, 7.7))) for a, b in zip(x, y)])
    h = 0.12 + hill + knoll + nz
    sd = sdist(x, y)
    h = -0.2 + (h + 0.2) * _ss(1.0, 2.4, sd)
    bed = -0.68 + 0.48 * _ss(0.25, 1.0, sd)
    h = np.where(sd < 1.0, bed, h)
    dx = np.maximum(np.maximum(X0 - x, x - X1), 0); dy = np.maximum(Y0 - y, 0)
    w = 1 - _ss(0.0, 0.8, np.hypot(dx, dy))
    return h * (1 - w) + HPAD * w
def hz(x, y): return float(hgt(x, y)[0])
_BA = math.atan2(-0.14, 0.66); _BC = np.array([2.75, -0.75]); _BW = np.array([math.cos(_BA), math.sin(_BA)])
def blocked(x, y, r):
    """디딤돌(길 중심 r 이내)·다리 위에는 식물 없음"""
    if path_d(x, y)[0] < r: return True
    q = np.array([x, y]) - _BC; u = q @ _BW; v = q @ np.array([-_BW[1], _BW[0]])
    return abs(u) < 1.3 and abs(v) < 0.55

# ------------------------------------------------------------------ 재질
GROUND_IMG = None
def b_ground(g, geo):
    P = geo.outputs['Position']; x, y, z = g.sep(P)
    zz = g.m('MULTIPLY_ADD', g.noise(P, 1.6), 0.35, g.m('MULTIPLY_ADD', g.noise(P, 6.0, 2.0), 0.10, z))
    f = g.m('DIVIDE', g.m('SUBTRACT', zz, GB), 2.75, clamp=True)
    st = g.ramp(f, [(0.0, '#6E675F'), (0.20, '#6E675F'), (0.235, '#8E7B66'), (0.40, '#8E7B66'), (0.435, '#9A7258'), (0.60, '#9A7258'), (0.635, '#6B4A39'), (0.785, '#6B4A39'), (0.815, '#55392C'), (0.85, '#55392C'), (0.875, '#4A3328')])
    vo = g.N.new('ShaderNodeTexVoronoi'); g.L.new(P, vo.inputs['Vector']); vo.inputs['Scale'].default_value = 7
    peb = g.ramp(vo.outputs['Distance'], [(0.06, '#FFFFFF'), (0.09, '#000000')])
    side = g.mixc(peb, st, C('#B8AA98'))
    tx = g.N.new('ShaderNodeTexImage'); tx.image = GROUND_IMG; tx.extension = 'EXTEND'
    uv = g.comb(g.m('DIVIDE', g.m('ADD', x, H), 2 * H), g.m('DIVIDE', g.m('ADD', y, H), 2 * H), 0.0)
    g.L.new(uv, tx.inputs['Vector'])
    nx, ny, nz = g.sep(geo.outputs['Normal'])
    return g.mixc(g.m('GREATER_THAN', nz, 0.6), side, tx.outputs['Color'])

def b_woodcut(g, geo):
    """나이테: 가지 중심선 속성(cen)·반지름(rad) 기준 → 어느 가지든 그 가지의 단면 고리"""
    P = geo.outputs['Position']
    cen = g.attr('cen', 'GEOMETRY', 'Vector'); rad = g.sep(g.attr('rad', 'GEOMETRY', 'Vector'))[0]
    vm = g.N.new('ShaderNodeVectorMath'); vm.operation = 'DISTANCE'; g.L.new(P, vm.inputs[0]); g.L.new(cen, vm.inputs[1])
    r = vm.outputs['Value']
    rr = g.m('DIVIDE', r, g.m('MAXIMUM', rad, 0.004))
    ring = g.m('FRACT', g.m('MULTIPLY_ADD', r, 70.0, g.m('MULTIPLY', g.noise(P, 6.0), 0.9)))
    wood = g.ramp(ring, [(0.0, '#E2C39A'), (0.55, '#D0AA80'), (0.82, '#A57A56'), (1.0, '#E2C39A')])
    wood = g.mixc(g.m('MULTIPLY', g.m('LESS_THAN', rr, 0.55), 0.55), wood, C('#A0603F'))
    return g.mixc(g.m('GREATER_THAN', rr, 0.9), wood, C('#4F4134'))

IMG_N = 512
GROUND_IMG = bpy.data.images.new('groundmap', IMG_N, IMG_N)
gx = -H + (np.arange(IMG_N) + .5) / IMG_N * 2 * H
GX, GY = np.meshgrid(gx, gx)
Z = zones(GX.ravel(), GY.ravel())
soil = L3('#7A6449'); trod = L3('#9C8466'); under = L3('#5A6C32'); under2 = L3('#70833C'); litter = L3('#6E5A3A')
v = (0.5 + 0.5 * Z['nz'])[:, None]
col = under * (1 - v) + under2 * v
col = col * (1 - Z['shade'][:, None] * 0.6) + litter * Z['shade'][:, None] * 0.6
dpm = np.clip((Z['dp'] - 0.1) / 0.3, 0, 1)[:, None]
col = np.where(Z['bare'][:, None], trod * (1 - dpm) + soil * dpm, col)
col = np.where((Z['sd'] < 0.85)[:, None], L3('#86735A'), col)
px = np.concatenate([col, np.ones((len(col), 1))], 1).astype(np.float32)
GROUND_IMG.pixels.foreach_set(px.ravel()); GROUND_IMG.pack()

# 아틀라스 (모든 식물 기관 텍스처)
AT = Atlas(4096, 512)
wr, wrect = AT.alloc(); AT.paint(wrect, lambda X, Y: np.ones(X.shape + (3,)))
M = dict(uv_stem=(wr[0] + 0.001, wr[1] + 0.001, wr[2] - 0.001, wr[3] - 0.001), uv_white=np.array([(wr[0] + wr[2]) / 2, (wr[1] + wr[3]) / 2]))
M['uv_white_px'] = M['uv_stem']
LEAF_T = [oak.leaf_template(AT, s, fill=0.12, tol=0.0028, mx=0.04) for s in range(8)]
GUV = grass.grass_tile(AT)
DP = FL.daisy_parts(AT, rng); HP = {'bell': FL.bell_tmpl(AT, rng), 'lin': FL.linear_leaf(AT)}
CP = FL.clover_parts(AT, rng); BP = FL.buttercup_parts(AT, rng)
ATIMG = AT.image()
tlog('atlas', AT.k, 'tiles', 'leaf tris', [t['ntri'] for t in LEAF_T])

bark_fn = b_patch('#5C5146', '#83786A', '#6E7354', 7.0, (4, 4, 0.5), acc=0.45)      # 껍질: 세로로 긴 얼룩 + 이끼빛
SKIN=(0.95, 0.66, 0.72); WALL=(0.72, 0.62, 0.84); ROOF=(0.80, 0.52, 0.70); HERB=(0.62, 0.68, 0.88)
HG = HUE['green']; HE = HUE['earth']
BR_P = (9.0, 0.8, (1, 1, 1))      # 식물 붓결: 잎·풀 무리 단위의 작은 얼룩, 약하게
BR_S = (3.2, 1.0, (1, 1, 1))      # 돌·벽
BR_W = (3.0, 1.0, (1, 1, 6))      # 나무판: 결 방향으로 늘림
BR_C = (6.0, 0.7, (1, 1, 1))      # 천·피부
MAT = dict(
    ground=toon('ground', b_ground, ao=0.3, aostr=0.4, tint=(0.60, 0.64, 0.86), rim=0, hue=HE, brush=(2.2, 1.0, (1, 1, 1))),
    bark=toon('bark', bark_fn, tint='bark', ao=0.5, brush=(5.0, 1.0, (3, 3, 0.5))),
    barkclip=toon('barkclip', bark_fn, clip=H, tint='bark', rim=0.2, aostr=0, brush=(5.0, 1.0, (3, 3, 0.5))),
    woodcut=toon('woodcut', b_woodcut, tint='earth', rim=0, brush=BR_S),
    leaf=toon('leaf', b_tex(ATIMG, back=('#B9C78E', 0.45)), clip=H, ao=0.7, aostr=0.45, tint='green', rim=0.22, brush=(4.0, 0.9, (1, 1, 1))),
    litter=toon('litter', b_tex(ATIMG, back=None), clip=H, ao=0.2, aostr=0.5, tint='earth', up=0.85, rim=0, brush=BR_P),
    grass=toon('grass', b_tex(ATIMG, back=None), clip=H, ao=0.22, aostr=0.35, tint='green', up=0.8, rim=0.15, brush=(5.0, 0.9, (1, 1, 1))),
    herb=toon('herb', b_tex(ATIMG, back=('#E6EAC6', 0.15)), clip=H, ao=0.15, aostr=0.5, tint=HERB, up=0.5, rim=0.18, hue=(0.02, -0.01), brush=BR_P),
    stone=toon('stone', b_patch('#B1A594', '#958A7C', '#9C9C76', 4.0), tint='stone', brush=BR_S),
    stone2=toon('stone2', b_patch('#8C847A', '#756E66', '#7C7488', 4.0), tint='stone', brush=BR_S),
    path=toon('path', b_patch('#CDBBA0', '#B9A487', '#C9A690', 5.0), tint=(0.64, 0.62, 0.82), brush=BR_S),
    wall=toon('wall', b_patch('#EADBC4', '#DCC8AE', '#E8CDBE', 2.0), tint=WALL, hue=(-0.012, 0.008), brush=(2.0, 0.8, (1, 1, 1))),
    beam=toon('beam', b_patch('#5B4235', '#6A4E3E', None, 3.0, (1, 1, 6)), tint='earth', brush=BR_W),
    roof=toon('roof', b_patch('#B9786A', '#C28672', '#A8695F', 3.0), tint=ROOF, hue=(-0.018, 0.015), brush=BR_S),
    roof2=toon('roof2', b_patch('#A56A5E', '#B07566', '#94605A', 3.0), tint=ROOF, hue=(-0.018, 0.015), brush=BR_S),
    wood=toon('wood', b_patch('#8A6450', '#76523F', '#84705F', 3.0, (1, 1, 8)), tint='earth', brush=BR_W),
    water=toon('water', b_noise_s('#79A6CC', '#9CC0DE', 1.2, (1, 3, 1)), tint='water', rim=0, aostr=0, spec=(0.06, 2.0), brush=(1.5, 0.7, (1, 3, 1)), env=0.5),
    glass=None,
    cloak=toon('cloak', b_flat('#4B3E52'), hue=(-0.03, 0.02), brush=BR_C), cloakin=toon('cloakin', b_flat('#6C5A78'), hue=(-0.03, 0.02), brush=BR_C),
    hat=toon('hat', b_flat('#3F3547'), hue=(-0.03, 0.02), brush=BR_C),
    band=toon('band', b_flat('#A88462'), tint='earth', brush=BR_C), skin=toon('skin', b_flat('#F2DDCB'), tint=SKIN, hue=(-0.02, 0.01), brush=(6.0, 0.35, (1, 1, 1))),
    hair=toon('hair', b_flat('#5A3F3B'), spec=(0.25, 1.2), hue=HE, brush=BR_C),
    blouse=toon('blouse', b_flat('#F1E8DC'), tint='white', brush=BR_C), boots=toon('boots', b_flat('#4A3631'), tint='earth', brush=BR_C),
    bag=toon('bag', b_flat('#8A6248'), tint='earth', brush=BR_C),
    eye=toon('eye', b_flat('#3A2A2E'), rim=0, brush=(6.0, 0.0, (1, 1, 1)), env=0), lav=toon('lav', b_flat('#A18BC9'), brush=BR_C),
    mcap=toon('mcap', b_flat('#B8574A'), tint=ROOF, hue=(-0.018, 0.015), brush=BR_C),
)
gm = bpy.data.materials.new('glass'); gm.use_nodes = True
_e = gm.node_tree.nodes.new('ShaderNodeEmission'); _e.inputs['Color'].default_value = C('#FFD9A0'); _e.inputs['Strength'].default_value = 2.5
gm.node_tree.links.new(_e.outputs[0], gm.node_tree.nodes['Material Output'].inputs['Surface']); MAT['glass'] = gm
CUTMAT = bpy.data.materials.new('CUT')

# ------------------------------------------------------------------ 고체(지형·집·다리·울타리 — 이전 목업 재사용)
_src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '_old_solids.py'), encoding='utf-8').read().split('# mushrooms')[0]
_a = _src.index('# ground + stream channel'); _b = _src.index('# bank & scattered rocks')
exec(_src[:_a] + _src[_b:])
# 지형: 높이맵 상면 + 큐브 옆면(단면) + 바닥 — 큐브 경계에서 정확히 끝나므로 절단 불필요
NG = 200; gx_ = np.linspace(-H, H, NG + 1); TX, TY = np.meshgrid(gx_, gx_)
TZ = hgt(TX.ravel(), TY.ravel()).reshape(TX.shape)
tm = MB(); nn = NG + 1
Vt = np.stack([TX.ravel(), TY.ravel(), TZ.ravel()], 1)
ii, jj = np.meshgrid(np.arange(NG), np.arange(NG))
a_ = (jj * nn + ii).ravel()
quads = np.stack([a_, a_ + 1, a_ + nn + 1, a_ + nn], 1).ravel()
tm.add(Vt, quads, np.full(NG * NG, 4), L3('#FFFFFF'))
def side(idx):     # 경계 정점열(반시계) → 아래로 내린 옆면
    top = Vt[idx]; bot = top.copy(); bot[:, 2] = GB
    V = np.concatenate([top, bot]); k = len(idx)
    lp = np.stack([np.arange(k - 1) + k, np.arange(k - 1) + k + 1, np.arange(k - 1) + 1, np.arange(k - 1)], 1).ravel()
    tm.add(V, lp, np.full(k - 1, 4), L3('#FFFFFF'))
side(np.arange(nn)[::-1] * 0 + np.arange(nn))                       # y=-H (아래 변)
side(np.arange(nn) * nn + NG)                                       # x=+H
side((NG * nn + np.arange(nn))[::-1])                               # y=+H
side((np.arange(nn) * nn)[::-1])                                    # x=-H
tm.add([(-H, -H, GB), (H, -H, GB), (H, H, GB), (-H, H, GB)], [3, 2, 1, 0], [4], L3('#FFFFFF'))
terrain = tm.build('ground', MAT['ground'], smooth=True)
obox('water', (1.75, -1.75, WATER - 0.2), (1.56, 12, 0.4), (0, 0, math.radians(-45)), MAT['water'])
# 고체를 지형 위로
HOUSE = ('wall', 'plinth', 'bfv', 'bfh', 'bsv', 'bsh', 'door', 'win', 'gable', 'roof', 'sh', 'chimney')
for o in list(bpy.data.objects):
    n = o.name; x, y = o.location.x, o.location.y
    if n.startswith(HOUSE): o.location.z += HPAD
    elif n.startswith(('plank', 'bbeam')): o.location.z += -0.17
    elif n.startswith(('fr1', 'fr2')): o.location.z += float(np.mean(hgt(np.linspace(-5.2, -2.2, 12), np.full(12, -1.6))))
    elif n.startswith('path'):
        aa = np.linspace(0, 6.283, 12, endpoint=False)
        o.location.z += float(np.max(hgt(x + 0.3 * np.cos(aa), y + 0.3 * np.sin(aa)))) - 0.02
    elif n.startswith(('bank', 'fp', 'sign')): o.location.z += hz(x, y) - 0.02
bpy.context.view_layer.update()
tlog('solids+terrain')

# ------------------------------------------------------------------ 참나무
for i, O in enumerate(OAKS):
    ox, oy = O['pos']
    def avoid(q, ox=ox, oy=oy):
        wx_, wy_, wz_ = q[0] + ox, q[1] + oy, q[2] + hz(ox, oy)
        return (X0 - 0.5 < wx_ < X1 + 0.5 and Y0 - 0.5 < wy_ and wz_ < 4.2)
    wood, twig, leaves = MB(), MB(), MB()
    info = oak.build_oak(np.random.default_rng(O['seed']), (ox, oy, hz(ox, oy) - 0.05), LEAF_T, wood, twig, leaves, H=O['H'], CR=O['CR'], trunk_h=O['trunk_h'],
                         avoid=avoid, n_att=6000 if i == 0 else 3000)
    wo = wood.build(f'oak{i}_wood', MAT['bark']); SOLIDS.append(wo)
    twig.build(f'oak{i}_twig', MAT['barkclip']); leaves.build(f'oak{i}_leaves', MAT['leaf'], custom=True)
    tlog('oak', i, info, 'leaf tris', leaves.ntri())

# 낙엽(참나무 아래): 마른 잎 색, 땅에 눕고 말림
lit = MB(); LP, LR, LU, LS, LC = [], [], [], [], []
for O in OAKS:
    ox, oy = O['pos']
    for k in range(int(500 * O['CR'] / 3)):
        r = O['CR'] * np.sqrt(rng.random()) * 0.95; a = rng.uniform(0, 6.283)
        x, y = ox + np.cos(a) * r, oy + np.sin(a) * r
        z = zones(x, y)
        if z['bare'][0] and z['dp'][0] < 0.2: continue
        if abs(x) > MG or abs(y) > MG or in_stream(x, y, 0.9): continue
        LP.append([x, y, hz(x, y) + 0.004]); LR.append([np.cos(a + 2), np.sin(a + 2), rng.uniform(-0.1, 0.1)]); LU.append([rng.normal(0, .3), rng.normal(0, .3), 1])
        LS.append(rng.uniform(0.08, 0.12)); LC.append(L3(['#8E7A55', '#7E6A4A', '#A08F68', '#74624A', '#8C8458'][rng.integers(5)]) / L3('#5B7633') * 0.8)
R = frames_from(np.array(LR), up=np.array(LU, float))
tv = rng.integers(0, 8, len(LP))
for k in range(8):
    m = tv == k
    if m.any(): instance(lit, LEAF_T[k], np.array(LP)[m], R[m], np.array(LS)[m], np.array(LC)[m])
lit.build('litter', MAT['litter']); tlog('litter', len(LP))

# ------------------------------------------------------------------ 풀(구역별 포기)
GR = MB(); out = grass.new_out(); spk = []
N_C = 9000
cand = rng.uniform(-MG, MG, (N_C, 2))
Zc = zones(cand[:, 0], cand[:, 1])
for i in range(N_C):
    x, y = cand[i]
    if Zc['bare'][i]:
        if Zc['dp'][i] > 0.16 and Zc['sd'][i] > 0.9 and not blocked(x, y, 0.33) and rng.random() < 0.25 and not (X0 - .12 < x < X1 + .12 and y > Y0 - .12):   # 밟힌 길 가장자리 드문 포기
            grass.tussock(rng, (x, y, hz(x, y) - 0.005), rng.uniform(0.03, 0.06), 'poa', out, n_till=int(rng.integers(2, 4)))
        continue
    lawn, shade, moist, nz = Zc['lawn'][i], Zc['shade'][i], Zc['moist'][i], Zc['nz'][i]
    if blocked(x, y, 0.34): continue
    keep = 0.95 - 0.55 * shade
    if rng.random() > keep: continue
    if lawn > 0.5:
        h = rng.uniform(0.05, 0.1) * (1 + 0.4 * (1 - lawn)); kind = rng.choice(['rye', 'poa'], p=[0.55, 0.45]); nt = int(rng.integers(5, 10))
    elif shade > 0.35:
        h = rng.uniform(0.08, 0.16); kind = rng.choice(['fes', 'poa'], p=[0.6, 0.4]); nt = int(rng.integers(3, 7))
    else:
        h = rng.uniform(0.16, 0.30) * (1 + 0.35 * moist) * (0.9 + 0.2 * nz); pp = np.array([0.35 + 0.3 * moist, 0.4, 0.25 - 0.25 * moist]); kind = rng.choice(['rye', 'poa', 'fes'], p=pp / pp.sum()); nt = int(rng.integers(5, 12))
        if rng.random() < 0.18:
            spk += grass.culm(GR, rng, (x, y, hz(x, y) - 0.01), h * rng.uniform(1.6, 2.2), rng.choice(['lolium', 'agrostis']), M['uv_stem'])
    grass.tussock(rng, (x, y, hz(x, y) - 0.008), h, kind, out, dry_frac=0.06 + 0.06 * shade, n_till=nt)
nbl = grass.flush(GR, out, GUV, S=8)
# 골풀: 개울가 습지
for k in range(16):
    t = rng.uniform(-5.2, 5.2); sdn = rng.choice([-1, 1]); off = rng.uniform(0.95, 1.35)
    x = 1.75 + t / math.sqrt(2) + sdn * off / math.sqrt(2); y = -1.75 + t / math.sqrt(2) - sdn * off / math.sqrt(2)
    if abs(x) > MG or abs(y) > MG or path_d(x, y)[0] < 0.6: continue
    spk += grass.rush(GR, rng, (x, y, hz(x, y) - 0.02), M['uv_stem'])
grass.flush_spikelets(GR, spk, M['uv_white'])
GR.build('grass', MAT['grass']); tlog('grass blades', nbl, 'tris', GR.ntri())

# ------------------------------------------------------------------ 꽃(생태 위치)
M['herb'] = MB()
def scatter(n, cx, cy, sig, ok, fn, **kw):
    c = 0; tries = 0
    while c < n and tries < n * 30:
        tries += 1; x = cx + rng.normal(0, sig); y = cy + rng.normal(0, sig)
        if abs(x) > MG or abs(y) > MG: continue
        z = zones(x, y)
        if z['bare'][0] or not ok(z) or blocked(x, y, 0.42): continue
        fn(rng, (x, y, hz(x, y) - 0.004), **kw); c += 1
    return c
cnt = {}
# 데이지: 밟히는 짧은 잔디(길가·집 앞) — 클론 무리
cnt['daisy'] = 0
for k in range(34):
    p = PA[rng.integers(len(PA))] + rng.normal(0, 0.5, 2)
    cnt['daisy'] += scatter(int(rng.integers(3, 9)), p[0], p[1], 0.14, lambda z: z['lawn'][0] > 0.45 and z['shade'][0] < 0.5, lambda r, c: FL.daisy(r, c, DP, M, scale=1.15))
for k in range(8):
    cnt['daisy'] += scatter(5, rng.uniform(X0, X1), rng.uniform(2.3, 2.9), 0.2, lambda z: z['lawn'][0] > 0.4, lambda r, c: FL.daisy(r, c, DP, M, scale=1.15))
# 토끼풀: 길가·잔디(밟힘에 강함) — 기는줄기 매트
cnt['clover'] = 0
for k in range(70):
    p = PA[rng.integers(len(PA))] + rng.normal(0, 0.45, 2)
    cnt['clover'] += scatter(1, p[0], p[1], 0.05, lambda z: z['lawn'][0] > 0.3, lambda r, c: FL.clover_patch(r, c, CP, M, scale=1.1))
# 해어벨: 건조·양지 초지(바위 주변, 개울에서 먼 곳)
cnt['harebell'] = 0
for k in range(16):
    x, y = rng.uniform(-H, H, 2)
    cnt['harebell'] += scatter(int(rng.integers(2, 6)), x, y, 0.3, lambda z: z['moist'][0] < 0.15 and z['shade'][0] < 0.25 and z['lawn'][0] < 0.4, lambda r, c: FL.harebell(r, c, HP, M, scale=1.1))
# 미나리아재비: 습한 초지(개울 쪽)
cnt['buttercup'] = 0
for k in range(12):
    t = rng.uniform(-4, 4); sdn = rng.choice([-1, 1]); off = rng.uniform(1.4, 2.4)
    x = 1.75 + t / math.sqrt(2) + sdn * off / math.sqrt(2); y = -1.75 + t / math.sqrt(2) - sdn * off / math.sqrt(2)
    cnt['buttercup'] += scatter(int(rng.integers(2, 5)), x, y, 0.35, lambda z: z['moist'][0] > 0.0 and z['lawn'][0] < 0.5 and z['shade'][0] < 0.4, lambda r, c: FL.buttercup(r, c, BP, M, scale=1.0))
M['herb'].build('herbs', MAT['herb']); tlog('flowers', cnt, 'tris', M['herb'].ntri())

# ------------------------------------------------------------------ 마녀(대용) + 고체 절단
_w = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '_old_witch.py'), encoding='utf-8').read()
_k = _w.index('# =========================================================== boolean clip')
exec(_w[:_k])
_wz = hz(wx, wy)
for o in bpy.data.objects:
    if o.name.startswith('w_'): o.location.z += _wz
bpy.context.view_layer.update()
exec(_w[_k:])
# 절단면 나이테: 잘린 면 묶음마다 중심(=가지 중심)과 반지름을 모서리 속성으로 → 그 가지의 고리
import bmesh as _bm
for o in bpy.data.objects:
    if not o.name.endswith('_wood'): continue
    me = o.data; wi = [i for i, m_ in enumerate(me.materials) if m_ and m_.name == 'woodcut']
    if not wi: continue
    bm = _bm.new(); bm.from_mesh(me); bm.faces.ensure_lookup_table()
    cutf = [f for f in bm.faces if f.material_index in wi]
    seen = set(); groups = []
    for f in cutf:
        if f.index in seen: continue
        st = [f]; g_ = []; seen.add(f.index)
        while st:
            ff = st.pop(); g_.append(ff)
            for e in ff.edges:
                for nf in e.link_faces:
                    if nf.material_index in wi and nf.index not in seen: seen.add(nf.index); st.append(nf)
        groups.append(g_)
    for nm in ('cen', 'rad'):
        if nm in bm.verts.layers.float_vector: bm.verts.layers.float_vector.remove(bm.verts.layers.float_vector[nm])
    cl = bm.loops.layers.float_vector.new('cen'); rl = bm.loops.layers.float_vector.new('rad')
    for g_ in groups:
        vs = {v.index: v.co.copy() for ff in g_ for v in ff.verts}
        cen = sum(vs.values(), Vector()) / len(vs); rad = max((c - cen).length for c in vs.values())
        cw = o.matrix_world @ cen
        for ff in g_:
            for lo in ff.loops: lo[cl] = cw; lo[rl] = Vector((rad, 0, 0))
    for nm in ('cen', 'rad'):
        if nm in me.attributes: me.attributes.remove(me.attributes[nm])
    bm.to_mesh(me); bm.free()
    tlog('woodcut groups', o.name, len(groups))

# ------------------------------------------------------------------ 외곽선(역방향 껍질) — 소품·집·마녀만
OLC = dict(wall='#6E5847', beam='#33241D', roof='#5E3631', roof2='#55302C', wood='#3E2A21', stone='#544C44', stone2='#46403A', path='#6A5A47',
           cloak='#241C2A', cloakin='#2E2436', hat='#201A26', band='#4E3A2A', skin='#8A5A50', hair='#2A1C1B', blouse='#7A6E66', boots='#231915',
           bag='#3E2A20', eye='#1A1214', lav='#4A3A66', mcap='#5A2622', glass='#6E4A2A')
_olm = {}
def olmat(nm):
    h = OLC.get(nm, '#33272E')
    if h in _olm: return _olm[h]
    m = bpy.data.materials.new('OL_' + nm); m.use_nodes = True; nt = m.node_tree
    for n in list(nt.nodes): nt.nodes.remove(n)
    o_ = nt.nodes.new('ShaderNodeOutputMaterial'); e_ = nt.nodes.new('ShaderNodeEmission'); e_.inputs['Color'].default_value = C(h)
    nt.links.new(e_.outputs[0], o_.inputs['Surface']); m.use_backface_culling = True; _olm[h] = m; return m
nol = 0
SKIP = ('ground', 'water', 'oak', 'grass', 'herbs', 'litter', 'chan')
for o in list(bpy.data.objects):
    if o.type != 'MESH' or o.name.startswith(SKIP) or not o.data.materials: continue
    m0 = o.data.materials[0].name if o.data.materials[0] else ''
    # s2: 물체 배율을 메시에 굽고(비균일 배율이면 껍질 두께가 축마다 달라져 테두리가 어긋난다) 겹친 정점을 붙인 뒤,
    #     면에서 정확히 같은 거리만큼 민다(even offset) → 테두리 두께가 모든 변에서 같고 모서리에서 이어진다
    if any(abs(c_ - 1.0) > 1e-6 for c_ in o.scale):
        if o.data.users > 1: o.data = o.data.copy()
        o.data.transform(Matrix.Diagonal((*o.scale, 1.0))); o.scale = (1, 1, 1)
    _b = bmesh.new(); _b.from_mesh(o.data); bmesh.ops.remove_doubles(_b, verts=_b.verts, dist=1e-5); _b.to_mesh(o.data); _b.free()
    th = 0.006 if o.name.startswith('w_') else 0.012
    k = len(o.data.materials); o.data.materials.append(olmat(m0))
    md = o.modifiers.new('outline', 'SOLIDIFY'); md.thickness = th; md.offset = 1.0; md.use_flip_normals = True
    md.use_rim = False; md.material_offset = k; md.use_quality_normals = True; md.use_even_offset = True
    nol += 1
tlog('outlines', nol)

# ------------------------------------------------------------------ 조명·카메라·렌더
cam, sun = stage()
def render2(fn, rx=1600, ry=900, spp=64): render(os.path.join(OUT, fn), rx, ry, spp); tlog('R', fn)
if MODE == 'test':
    place(cam, 45, 35, 21, (0, 0, 0.6), lens=40); render2('s2t_hero.png', 1280, 720, 24)
    place(cam, -20, 16, 2.0, (1.5, -0.2, hz(1.5, -0.2) + 0.1), lens=45); render2('s2t_path.png', 1280, 720, 24)
    place(cam, 330, 22, 3.2, (-1.6, -2.4, hz(-1.6, -2.4) + 0.2), lens=45); render2('s2t_meadow.png', 1280, 720, 24)
    place(cam, 20, 24, 3.4, (1.75, -1.75, 0.0), lens=50); render2('s2t_bridge.png', 1280, 720, 24)
else:
    place(cam, 45, 35, 21, (0, 0, 0.6), lens=40); render2('s2_hero_045.png')
    place(cam, 0, 35, 21, (0, 0, 0.6), lens=40); render2('s2_000.png')
    place(cam, 315, 35, 21, (0, 0, 0.6), lens=40); render2('s2_315.png')
    place(cam, 270, 35, 21, (0, 0, 0.6), lens=40); render2('s2_270.png')
    place(cam, 25, 28, 8.5, (wx, wy, 0.8 + _wz), lens=50); render2('s2_closeup.png')
    place(cam, -20, 16, 2.0, (1.5, -0.2, hz(1.5, -0.2) + 0.1), lens=45); render2('s2_macro_길가.png')
    place(cam, 200, 14, 2.6, (2.9, -2.2, hz(2.9, -2.2) + 0.2), lens=45); render2('s2_macro_개울가.png')
    place(cam, 330, 22, 3.2, (-1.6, -2.4, hz(-1.6, -2.4) + 0.2), lens=45); render2('s2_macro_초지.png')
    place(cam, 70, 10, 6.0, (-2.75, 1.15, hz(-2.75, 1.15) + 2.4), lens=40); render2('s2_macro_참나무.png')
    place(cam, 270, 22, 4.5, (-4.0, 1.2, hz(-3.9, 1.2) + 1.2), lens=45); render2('s2_macro_단면.png')
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, '셰이딩목업_s2.blend'))
tlog('DONE')
