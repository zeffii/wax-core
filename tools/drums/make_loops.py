# Practice loops with known contents: python3 make_loops.py PART COUNT train|test|atest|all, in a folder with tdm/, dirt/ and acoustic/ (README.md).
# Writes truth_SPLIT_PART.tsv (what plays where) and out_SPLIT_PART.tsv (what wax-drums measured).
import os, sys, re, random, subprocess, numpy as np, glob, wave, zlib
part, count, split = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
SR = 44100
KIND = dict(bd='kick', sd='snare', cp='clap', hh='hat', oh='hat', rd='ride', cr='crash', perc='perc', rim='perc', ht='perc', mt='perc', lt='perc', cb='perc', sh='perc', tb='perc', misc='perc', fx='perc')
def rd(p):
    try:
        w = wave.open(p); n, ch, sw, sr = w.getnframes(), w.getnchannels(), w.getsampwidth(), w.getframerate(); b = w.readframes(min(n, sr * 4))
    except Exception: return None
    if sw == 2: x = np.frombuffer(b, '<i2').astype('f4') / 32768
    elif sw == 3: a = np.frombuffer(b, 'u1').reshape(-1, 3).astype('i4'); v = a[:, 0] | a[:, 1] << 8 | a[:, 2] << 16; x = ((v ^ 0x800000) - 0x800000).astype('f4') / 8388608
    elif sw == 1: x = (np.frombuffer(b, 'u1').astype('f4') - 128) / 128
    else: return None
    x = x[:len(x) // ch * ch].reshape(-1, ch).mean(1)
    if sr != SR and len(x): x = np.interp(np.arange(0, len(x), sr / SR), np.arange(len(x)), x).astype('f4')
    m = abs(x).max() if len(x) else 0
    if m < 1e-3 or len(x) < 500: return None
    x = x / m; i = int(np.argmax(abs(x) > 0.05)); return x[max(0, i - 40):]
KITS = {}
for d in sorted(glob.glob('tdm/machines/*')):
    m = os.path.basename(d); test = zlib.crc32(m.encode()) % 5 == 0
    if split != 'all' and test != (split in ('test', 'atest')): continue
    for s in os.listdir(d):
        k = KIND.get(s.split('-')[-1])
        if k:
            for f in glob.glob(f'{d}/{s}/*.wav') + glob.glob(f'{d}/{s}/*.WAV'): KITS.setdefault(m, {}).setdefault((k, s.split('-')[-1]), []).append(f)
for d, k, sub in ([(d, 'kick', 'bd') for d in ('clubkick', 'popkick', 'hardkick', 'kicklinn', 'reverbkick')] + [('realclaps', 'clap', 'cp'), ('linnhats', 'hat', 'hh')] if split == 'all' else []) + [('bd','kick','bd'),('808bd','kick','bd'),('sn','snare','sd'),('808sd','snare','sd'),('cp','clap','cp'),('hc','hat','hh'),('ho','hat','oh'),('808hc','hat','hh'),('808oh','hat','oh'),('808cy','crash','cr'),('cr','crash','cr'),('808ht','perc','ht'),('808mt','perc','mt'),('808lt','perc','lt'),('808lc','perc','perc'),('808hc','perc','perc') if False else ('can','perc','perc'),('bottle','perc','perc'),('tabla2','perc','perc'),('cb','perc','cb')]:
    fs = sorted(glob.glob(f'dirt/{d}/*.[wW][aA][vV]')); fs = [f for f in fs if split == 'all' or (zlib.crc32(f.encode()) % 5 == 0) == (split == 'test')]
    if fs: KITS.setdefault('dirt_' + ('808' if '808' in d else 'club' if 'kick' in d else 'x'), {}).setdefault((k, sub), []).extend(fs)
for i in range(240 if split != 'test' else 60):   # driven electronic kicks, and toms of the same make
    KITS.setdefault(f'made{i % 12}', {}).setdefault(('kick', 'bd'), []).append(f'made:{split}:bd:{i}')
    KITS[f'made{i % 12}'].setdefault(('perc', 'lt'), []).append(f'made:{split}:lt:{i}')
def made(name):
    _, sp, what, i = name.split(':'); q = np.random.default_rng(int(i) * 2 + (what == 'bd') + (99991 if sp == 'test' else 0)); n = int(SR * 1.0); t = np.arange(n) / SR
    end = q.uniform(38, 62) if what == 'bd' else q.uniform(80, 190); up = q.uniform(1.5, 9) if what == 'bd' else q.uniform(1.1, 2)
    f = end * (1 + (up - 1) * np.exp(-t / 10 ** q.uniform(-2.1, -.85))); x = np.sin(2 * np.pi * np.cumsum(f) / SR) * np.exp(-(t / q.uniform(.06, .4)) ** q.uniform(1, 2.5))
    x = np.tanh(x * 10 ** q.uniform(0, 1.3)); c = q.normal(0, 1, n) * np.exp(-t / 10 ** q.uniform(-3.1, -1.7)) * q.uniform(0, .6); x = x + c
    if q.random() < .4: x = np.tanh(x * q.uniform(1, 4))
    keep = int(SR * q.uniform(.15, 1)); x[keep:] = 0; x[max(0, keep - 200):keep] *= np.linspace(1, 0, min(200, keep)); return (x / abs(x).max()).astype('f4')
names = list(KITS); cache = {}
def get(f):
    if f not in cache:
        if len(cache) > 1500: cache.clear()
        cache[f] = made(f) if f.startswith('made:') else rd(f)
    return cache[f]
R = random.Random(part * 977 + (1 if split == 'test' else 0))
ALL = {}
for m in names:
    for (k, sub), fs in KITS[m].items(): ALL.setdefault((k, sub), []).append((m, fs))
def pick(sub, m):
    k = (KIND[sub], sub)
    if R.random() < 0.5 and k in KITS[m]: fs = KITS[m][k]
    elif k in ALL: fs = R.choice(ALL[k])[1]      # any machine first, then any of its files
    else: return None
    return get(R.choice(fs))
AK = {}
for k in sorted(os.listdir('acoustic')):
    if split != 'all' and (k in ('muld', 'gretschcat')) != (split in ('test', 'atest')): continue
    AK[k] = {sub: sorted(glob.glob(f'acoustic/{k}/{sub}/*.wav')) for sub in os.listdir(f'acoustic/{k}')}
def drummer(step, N):   # a recorded kit, played: a steady hat or ride, kick and snare, a new take each time, nothing cut off
    kit = AK[R.choice(list(AK))]; mix = np.zeros(N, 'f4'); ev = []; tune = {s: 2 ** (R.gauss(0, 1.5) / 12) for s in kit}; all_ = 2 ** (R.gauss(0, 1.5) / 12)
    parts = {'bd': [t for t in range(16) if R.random() < (.55 if t in (0, 8, 10) else .12)], 'sd': [t for t in range(16) if R.random() < (.85 if t in (4, 12) else .1)]}
    time_ = R.choice(['hh', 'hh', 'rd', 'rd', 'oh', None]); every = R.choice([1, 2, 2, 2, 4])
    if time_: parts[time_] = [t for t in range(0, 16, every) if R.random() < .93]
    for s, p in (('oh', .07), ('cr', .02), ('lt', .03), ('ht', .03), ('mt', .03), ('rim', .04), ('perc', .05), ('hh', .05), ('rd', .02)):
        if s in kit and s not in parts and R.random() < .45: parts[s] = [t for t in range(16) if R.random() < p * 2]
    gain = dict(bd=R.uniform(.6, 1), sd=R.uniform(.6, 1), hh=R.uniform(.12, .5), oh=R.uniform(.15, .5), rd=R.uniform(.12, .5), cr=R.uniform(.3, .7))
    for s, ts in parts.items():
        if s not in kit: continue
        for t in ts:
            x = get(R.choice(kit[s]))
            if x is None: continue
            r = tune[s] * all_
            if abs(r - 1) > .01: x = np.interp(np.arange(0, len(x) - 1, r), np.arange(len(x)), x).astype('f4')
            v = gain.get(s, .6) * 10 ** (-abs(R.gauss(0, 3.5)) / 20) * (.35 if s == 'sd' and t not in (4, 12) and R.random() < .6 else 1)
            at = max(0, int((t * step + R.gauss(0, .005) + .004) * SR)); y = x[:N - at] * v; mix[at:at + len(y)] += y; ev.append((at, s, v * float(abs(x[:3000]).max())))
    if R.random() < .5:   # a room
        q = np.random.default_rng(R.randrange(1 << 30)); n = int(SR * R.uniform(.1, .7)); ir = q.normal(0, 1, n) * np.exp(-np.arange(n) / (n / 5)); ir /= np.sqrt((ir ** 2).sum()); size = 1 << (N + n).bit_length()
        mix = mix + R.uniform(.05, .45) * np.fft.irfft(np.fft.rfft(mix, size) * np.fft.rfft(ir, size), size)[:N].astype('f4')
    if R.random() < .5:   # an old record, an old sampler
        F = np.fft.rfft(mix); f = np.fft.rfftfreq(N, 1 / SR); c = R.uniform(5000, 15000); mix = np.fft.irfft(F / np.sqrt(1 + (f / c) ** 8) * (f / (f + R.uniform(5, 60))), N).astype('f4')
    return mix, ev
RATE = dict(bd=1, sd=1, cp=1, hh=1, oh=1, rd=1)
os.makedirs('tmp', exist_ok=True)
p = subprocess.Popen([os.environ.get('WAX_DRUMS', 'wax-drums'), '--measure'], stdin=subprocess.PIPE, stdout=open(f'out_{split}_{part}.tsv', 'w'), text=True)
truth = open(f'truth_{split}_{part}.tsv', 'w')
for n in range(count):
    m = R.choice(names); bpm = R.uniform(85, 176); step = 60 / bpm / 4; bars = 1
    subs = [s for s, pr in [('bd', .85), ('sd', .6), ('cp', .4), ('hh', .7), ('oh', .4), ('rd', .35), ('cr', .15), ('rim', .15), ('perc', .15), ('ht', .12), ('mt', .12), ('lt', .15), ('cb', .1), ('sh', .12), ('tb', .12), ('misc', .1)] if R.random() < pr]
    R.shuffle(subs); subs = subs[:R.randint(1, 5)]
    N = int((16 * step + 1.0) * SR); mix = np.zeros(N, 'f4'); ev = []
    if split == 'atest' or (split != 'test' and n % 2): subs = []; mix, ev = drummer(step, N)
    dense = R.uniform(0.08, 0.35)
    for s in subs:
        x = pick(s, m)
        if x is None: continue
        r = 2 ** (R.gauss(0, 1.2) / 12)
        x = np.interp(np.arange(0, len(x) - 1, r), np.arange(len(x)), x).astype('f4')
        gain = {'bd': 1, 'sd': .85, 'cp': .7, 'hh': .4, 'oh': .4, 'rd': .4, 'cr': .5}.get(s, .55) * 10 ** (R.gauss(0, 3.5) / 20)
        if R.random() < .3: ln = min(len(x), int(R.uniform(.05, .6) * SR)); x = x[:ln] * np.linspace(1, 0, ln, dtype='f4')
        prev = None
        for t in range(16):
            if R.random() < dense * (1.5 if s == 'hh' else 1):
                v = gain * 10 ** (-abs(R.gauss(0, 3)) / 20); at = int((t * step + R.gauss(0, .002) + .002) * SR); at = max(0, at)
                y = x[:N - at] * v
                if prev is not None and R.random() < .8:   # a sampler cuts its own voice
                    a0, ln = prev; k = at - a0
                    if 0 < k < ln: tail = last[k:]; mix[a0 + k:a0 + len(last)] -= tail
                mix[at:at + len(y)] += y; last = y; prev = (at, len(y)); ev.append((at, s, v * float(abs(x[:3000]).max())))
    if not ev: continue
    if R.random() < .5: mix = np.tanh(mix * R.uniform(.8, 2.2))
    if R.random() < .35: mix += np.random.default_rng(n).normal(0, 10 ** R.uniform(-4, -2.4), N).astype('f4')
    mix /= abs(mix).max() + 1e-9
    f = f'tmp/{split}{part}_{n}.wav'; w = wave.open(f, 'w'); w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes((mix * 32000).astype('<i2').tobytes()); w.close()
    truth.write(f'{n}\t{f}\t' + ' '.join(f'{a}:{s}:{v:.4f}' for a, s, v in ev) + '\n'); p.stdin.write(f'{n}\t{f}\n'); p.stdin.flush()
p.stdin.close(); p.wait()
for f in glob.glob(f'tmp/{split}{part}_*.wav'): os.remove(f)
