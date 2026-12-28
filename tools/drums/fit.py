# Fits the naming on out_*.tsv: python3 fit.py tests it on the kits held back; final.py fits it on everything and writes the C++ table.
import numpy as np, sys
from sklearn.neural_network import MLPClassifier
C = ['kick', 'snare', 'clap', 'hat', 'ride', 'perc']
G = dict(bd='kick', sd='snare', cp='clap', hh='hat', oh='hat', rd='ride')
def label(near):
    lv = {}
    for s, v in near: k = G.get(s, 'perc'); lv[k] = max(lv.get(k, 0), v)
    if not lv: return None
    top = max(lv, key=lv.get); rest = {k: v for k, v in lv.items() if k != top}
    m = max(rest.values(), default=0) / lv[top]
    if m < 0.12: return top
    if top == 'kick' and set(rest) <= {'hat', 'ride', 'perc'} and m < .7: return 'kick'
    if top in ('snare', 'clap') and set(rest) <= {'hat', 'ride'} and m < .6: return top
    return 'perc'
def load(split, parts):
    X, y, clean = [], [], []
    for p in parts:
        T = {}
        for l in open(f'truth_{split}_{p}.tsv'):
            n, f, e = l.rstrip('\n').split('\t'); T[n] = [(int(a), s, float(v)) for a, s, v in (q.split(':') for q in e.split())]
        for l in open(f'out_{split}_{p}.tsv'):
            q = l.rstrip('\n').split('\t')
            if len(q) != 50: continue
            a = int(q[2]); near = [(s, v) for t, s, v in T[q[0]] if -300 < t - a < 1300]; k = label(near)
            if k is None: continue
            X.append([float(v) for v in q[6:]]); y.append(C.index(k)); clean.append(len(near) == 1)
    return np.array(X, 'f4'), np.array(y), np.array(clean)
if __name__ == '__main__':
    X, y, c = load('train', [1, 2]); Xt, yt, ct = load('test', [1]); print(X.shape, np.bincount(y), Xt.shape, np.bincount(yt))
    m, s = X.mean(0), X.std(0) + 1e-3
    r = np.random.default_rng(1); idx = np.concatenate([r.choice(np.where(y == k)[0], min(25000, max(12000, (y == k).sum())), replace=True) for k in range(6)]); r.shuffle(idx)
    net = MLPClassifier((48, 24), alpha=2e-3, batch_size=512, learning_rate_init=2e-3, max_iter=45, early_stopping=False, random_state=1).fit((X[idx] - m) / s, y[idx])
    np.savez('net.npz', m=m, s=s, **{f'w{i}': w for i, w in enumerate(net.coefs_)}, **{f'b{i}': b for i, b in enumerate(net.intercepts_)})
    for Xt, yt, ct, nm in ((Xt, yt, ct, 'MACHINES'), (*load('atest', [1]), 'ACOUSTIC')):
     print(nm)
     P = net.predict_proba((Xt - m) / s)
     for th in (0, .55):
         q = P.argmax(1); q[P.max(1) < th] = 5
         for name, sel in (('all', slice(None)), ('single', ct)):
             cm = np.zeros((6, 6), int); np.add.at(cm, (yt[sel], q[sel]), 1)
             print(th, name, 'acc %.3f' % (np.trace(cm) / cm.sum()), ' '.join(f'{C[k]} P{100 * cm[k, k] / max(1, cm[:, k].sum()):.0f} R{100 * cm[k, k] / max(1, cm[k].sum()):.0f}' for k in range(6)))
         if th == .55: print(cm)
