# Sorts recorded drum kits (cloned as k_virt, k_rusty, k_swirly, k_muld, k_pumodi) into acoustic/KIT/PART/*.wav for make_loops.py.
import os, re, random, subprocess, glob
from concurrent.futures import ThreadPoolExecutor
r = random.Random(5); jobs = []
def add(kit, sub, files, most=36):
    files = sorted(files); r.shuffle(files)
    for i, f in enumerate(files[:most]): jobs.append((f, f'acoustic/{kit}/{sub}/{i:03d}.wav'))
G = lambda p: [f for f in glob.glob(p, recursive=True) if f.lower().endswith(('.wav', '.flac'))]
for mic in ('oh', 'mid', 'lofi', 'room'):
    B = f'k_virt/Samples/{mic}'
    for sub, d in dict(bd='kick', sd='snare', rd='ride', cr='crash', ht='htom', lt='ltom').items(): add(f'virt-{mic}', sub, G(f'{B}/{d}/**'))
    add(f'virt-{mic}', 'perc', G(f'k_virt/Samples/perc/{mic}/**'), 50); add(f'virt-{mic}', 'rd', G(f'{B}/flatride/**'))
    hh = G(f'{B}/hh/**'); add(f'virt-{mic}', 'oh', [f for f in hh if re.search('open|half|loose', f, re.I)]); add(f'virt-{mic}', 'hh', [f for f in hh if not re.search('open|half|loose', f, re.I)])
for mic in ('oh', 'cl'):
    B = 'k_rusty/Samples'
    m = lambda d, alt=(): [f for f in G(f'{B}/{d}/**') if f'/{mic}/' in f or (mic == 'cl' and any(f'/{a}/' in f for a in alt))]
    add(f'rusty-{mic}', 'bd', m('kick_24', ('kick',)) + m('kick_24_nodamp', ('kick',))); add(f'rusty-{mic}', 'sd', [f for f in m('snare_14', ('top',)) if re.search('center', f) and 'mallet' not in f])
    add(f'rusty-{mic}', 'rd', [f for d in ('ride_22', 'ride_sizzle_19') for f in m(d) if '/rd/' in f or 'bell' in f]); add(f'rusty-{mic}', 'cr', m('crash_17') + m('china_18') + m('crash_sizzle_17'))
    add(f'rusty-{mic}', 'hh', [f for f in m('hihat_14') if re.search('/(tc|tc_s)/', f)]); add(f'rusty-{mic}', 'oh', [f for f in m('hihat_14') if re.search('/(o|ho|op|lo|open|half)[^/]*/', f)])
    add(f'rusty-{mic}', 'lt', m('tom_18') + m('tom_22')); add(f'rusty-{mic}', 'ht', m('tom_14')); add(f'rusty-{mic}', 'mt', m('tom_15'))
for w in ('', 'wet/', 'wetter/'):
    k = 'swirly' + w.strip('/'); d = lambda *n: [f for x in n for f in G(f'k_swirly/Samples/{w}{x}/**')]
    add(k, 'bd', d('marching_kick')); add(k, 'sd', d('snare_main', 'snare_edge')); add(k, 'hh', d('hat_tight', 'hat_closed', 'hat_foot')); add(k, 'oh', d('hat_open', 'hat_half', 'hat_quarter', 'hat_sizzling'))
    add(k, 'rd', d('ride')); add(k, 'cr', d('crash', 'china', 'splash', 'crash_broken')); add(k, 'lt', d('tom_floor', 'tom_mlow')); add(k, 'ht', d('tom_vhi', 'tom_mhi')); add(k, 'perc', d('cowbell', 'darbouka', 'djembe', 'hbongo', 'lbongo'), 60)
for sub, ds in dict(bd=['KdrumL', 'KdrumR'], sd=['Snare1', 'Snare2'], hh=['HihatClosed'], oh=['HihatOpen'], rd=['RideL', 'RideR', 'RideRBell'], cr=['CrashL', 'CrashR', 'China'], ht=['Tom1'], mt=['Tom2', 'Tom3'], lt=['Tom4']).items(): add('muld', sub, [f for d in ds for f in G(f'k_muld/samples/{d}/*')])
P = 'k_pumodi/PercussionInstruments/Drumsets/Pumodi_Gretsch_CatalinaMaple/Samples/'
for sub, n in dict(bd=['kick'], sd=['snare', 'snare snares off'], hh=['hh closed', 'hh foot'], oh=['hh open', 'hh close from open'], rd=['ride', 'ride bell'], cr=['crash 1', 'crash 2', 'crash 3', 'china', 'splash'], cp=['hand clap'], rim=['snare sidestick', 'stick click', 'snare rim'], ht=['tom 1'], mt=['tom 2'], lt=['tom 3']).items(): add('gretschcat', sub, [f for x in n for f in G(P + f'**/gretschDrumset_{x}_stereo.wav')])
def run(j):
    os.makedirs(os.path.dirname(j[1]), exist_ok=True); subprocess.run(['ffmpeg', '-v', 'quiet', '-y', '-i', j[0], '-ac', '1', '-ar', '44100', '-t', '3', '-c:a', 'pcm_s16le', j[1]])
with ThreadPoolExecutor(3) as e: list(e.map(run, jobs))
for k in sorted(os.listdir('acoustic')): print(k, {s: len(os.listdir(f'acoustic/{k}/{s}')) for s in sorted(os.listdir(f'acoustic/{k}'))})
