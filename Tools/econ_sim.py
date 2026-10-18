"""経済のおおまかなシミュレーション (ゲームの数字から、遊び方を仮定して、進み具合を見る)。
仮定: 手で拾うのは 65% の時間 / 掃除機は 1 往復 14 秒 / 傷物 = 買取 x0.1 / 回収機の列は最大 12 本。
"""
import math
import sys

# ---- ゲームの数字 (コードから) ----
EV = {3: 0.004, 4: 0.016, 5: 0.047, 6: 0.109, 7: 0.207}   # 拾った1枚あたりの役ボーナス期待値 ($)
CARD = 6000 / 52 / 100 * 0.1 * 100 / 100                    # 傷物のバラ → 混在セット $6 / 52枚 ($/枚)
CARD = 6.0 / 52
SORTED = 12.0 / 52
BANDED = SORTED * 1.3
BOXED = SORTED * 1.8

# スキル: 名前: (価格$, 成長, 最大Lv, 前提(名前,Lv))
S = {
    'Blower': (25, 5.0, 5, None), 'Vacuum': (float(sys.argv[1]) if len(sys.argv) > 1 else 50, 1, 1, None), 'VacuumPower': (250, 1.8, 5, ('Vacuum', 1)),
    'Generator': (25, 1, 1, None), 'Collector': (50, 1, 1, None), 'CollectorSpeed': (50, 1.8, 5, ('Collector', 1)),
    'Conveyor': (25, 1, 1, None), 'ConveyorSpeed': (100, 1.8, 5, ('Conveyor', 1)),
    'Sorter': (25, 1, 1, None), 'SorterSpeed': (100, 1.6, 10, ('Sorter', 1)),
    'Bander': (2500, 1, 1, ('Sorter', 1)), 'SortBander': (10000, 3.0, 2, ('Bander', 1)),
    'Haggler': (40, 1.8, 5, None), 'Pocket': (50, 2.2, 5, None), 'PickSpeed': (25, 2.0, 5, None),
    'CardHolder': (2500, 1, 1, ('Pocket', 5)), 'CardShooter': (25000, 1, 1, ('CardHolder', 1)),
    'Stack4': (10, 1, 1, None), 'Stack5': (100, 1, 1, ('Stack4', 1)), 'Stack6': (200, 1, 1, ('Stack5', 1)), 'Stack7': (300, 1, 1, ('Stack6', 1)),
}
TIER = {'Blower': 1, 'Vacuum': 1, 'VacuumPower': 2, 'Generator': 1, 'Collector': 1, 'CollectorSpeed': 2, 'Conveyor': 1, 'ConveyorSpeed': 2,
        'Sorter': 1, 'SorterSpeed': 2, 'Bander': 2, 'SortBander': 3, 'Haggler': 1, 'Pocket': 1, 'PickSpeed': 1, 'CardHolder': 2, 'CardShooter': 3,
        'Stack4': 1, 'Stack5': 2, 'Stack6': 3, 'Stack7': 4}
import os
TM = [float(x) for x in os.environ.get('TM', '1,1,1,1,1').split(',')]
for _k in list(S):
    _p, _g, _m, _r = S[_k]
    S[_k] = (_p * TM[TIER[_k] - 1], _g, _m, _r)
HOLDER_MULT = float(sys.argv[2]) if len(sys.argv) > 2 else 4
SHOOTER_MULT = float(sys.argv[3]) if len(sys.argv) > 3 else 10
MAX_LINES = 60
INFL = float(sys.argv[4]) if len(sys.argv) > 4 else 1.0
COST_COLLECTOR, COST_GEN, COST_CONV, COST_SORTER, COST_SORTBANDER = 150, 100, 30, 200, 800


class St:
    def __init__(self):
        self.lv = {k: 0 for k in S}
        self.lines = []   # 'raw' / 'sorted' / 'sb'
        self.money = 0.0
        self.t = 0
        self.log = []


def price(s, k):
    p, g, mx, req = S[k]
    return round(p * g ** s.lv[k])


def can(s, k):
    p, g, mx, req = S[k]
    if s.lv[k] >= mx:
        return False
    if req and s.lv[req[0]] < req[1]:
        return False
    return True


def carry(s):
    m = 100 * (1 + 0.15 * s.lv['Pocket'])
    if s.lv['CardShooter']:
        m *= SHOOTER_MULT
    elif s.lv['CardHolder']:
        m *= HOLDER_MULT
    return m


def hagg(s):
    return 1 + 0.05 * s.lv['Haggler']


def income(s):
    H = hagg(s)
    stack = 3 + sum(1 for k in ('Stack4', 'Stack5', 'Stack6', 'Stack7') if s.lv[k])
    hand = (10 + s.lv['PickSpeed']) * 0.65 * (CARD * H + EV[stack])
    vac = 0.0
    if s.lv['Vacuum']:
        cap = carry(s)
        rate = 180 * (1 + 0.25 * s.lv['VacuumPower'])
        vac = cap * CARD * H / (14 + cap / rate)
    man = max(hand, vac)
    mach = 0.0
    if s.lv['Generator'] and s.lv['Collector'] and s.lv['Conveyor']:
        coll = 25 * (1 + 0.6 * s.lv['CollectorSpeed'])
        conv = (100 + 40 * s.lv['ConveyorSpeed']) / 9
        sor = 4 * (1 + 0.5 * s.lv['SorterSpeed'])
        for ty in s.lines:
            if ty == 'raw':
                mach += min(coll, conv) * CARD * H
            elif ty == 'sorted':
                mach += min(coll, conv, sor) * SORTED * H
            else:
                mach += min(coll, conv, sor) * (BOXED if s.lv['SortBander'] >= 2 else BANDED) * H
    return man + mach


LINES_N = [0]


def line_cost(ty, n=None):
    n = LINES_N[0] if n is None else n
    c = (COST_COLLECTOR + COST_GEN / 2) * INFL ** n + 2 * COST_CONV
    return c + (0 if ty == 'raw' else (COST_SORTER if ty == 'sorted' else COST_SORTBANDER)) * INFL ** n


def best_line_type(s):
    if s.lv['SorterSpeed'] >= 5 and s.lv['SortBander'] >= 1:
        return 'sb'
    if s.lv['SorterSpeed'] >= 5 and s.lv['Sorter']:
        return 'sorted'
    return 'raw'


def options(s):
    base = income(s)
    out = []
    for k in S:
        if not can(s, k):
            continue
        s.lv[k] += 1
        d = income(s) - base
        s.lv[k] -= 1
        out.append((price(s, k), d, ('skill', k)))
    if s.lv['Generator'] and s.lv['Collector'] and s.lv['Conveyor'] and len(s.lines) < MAX_LINES:
        ty = best_line_type(s)
        s.lines.append(ty)
        d = income(s) - base
        s.lines.pop()
        out.append((line_cost(ty), d, ('line', ty)))
    # 古い列を、いまの最良の型へ作り直す
    ty = best_line_type(s)
    for i, old in enumerate(s.lines):
        if old != ty:
            s.lines[i] = ty
            d = income(s) - base
            s.lines[i] = old
            cost = (COST_SORTER if ty == 'sorted' else COST_SORTBANDER) - (0 if old == 'raw' else (COST_SORTER if old == 'sorted' else 0))
            out.append((cost, d, ('convert', i)))
            break
    return out


def apply(s, act):
    kind, v = act
    if kind == 'skill':
        s.lv[v] += 1
    elif kind == 'line':
        s.lines.append(v)
    else:
        s.lines[v] = best_line_type(s)


# ミッション (順番どおり): (名前, 買うもの [('skill',名前,価格)|('build',名前,建設費)|None], 報酬$)
MISS = [
    ('拾う10枚', None, 10), ('売る', None, 10),
    ('手札4枚', ('skill', 'Stack4'), 40), ('手札5枚', ('skill', 'Stack5'), 80),
    ('掃除機を開放', ('skill', 'Vacuum'), 50), ('掃除機で100枚吸う', None, 50),
    ('回収機を開放', ('skill', 'Collector'), 60), ('回収機を置く', ('build', COST_COLLECTOR), 100),
    ('発電機を開放', ('skill', 'Generator'), 50), ('発電機を置く', ('build', COST_GEN), 100),
    ('コンベアを開放', ('skill', 'Conveyor'), 50), ('コンベアを置く', ('build', COST_CONV), 60),
    ('回収機と納品ボックスをつなぐ', ('line', None), 250),
]


def combo_option(s, k):
    """分仕け機・帯掛け機のスキル: 買うと、列を新しい型へ作り直せる。スキル代 + 作り直しの費用で、収入の増えを見る"""
    base = income(s)
    s.lv[k] += 1
    ty = best_line_type(s)
    old = list(s.lines)
    cost = price_before = None
    s.lv[k] -= 1
    p = price(s, k)
    s.lv[k] += 1
    cost = p
    for i, o in enumerate(s.lines):
        if o != ty:
            cost += (COST_SORTER if ty == 'sorted' else COST_SORTBANDER) - (0 if o == 'raw' else (COST_SORTER if o == 'sorted' else 0))
            s.lines[i] = ty
    d = income(s) - base
    s.lines[:] = old
    s.lv[k] -= 1
    return cost, d


def run(hours=24):
    s = St()
    done_t = {}
    t = 0
    for name, buy, reward in MISS:
        if buy:
            kind, what = buy[0], buy[1]
            if kind == 'skill':
                cost = price(s, what)
            elif kind == 'build':
                cost = what
            else:
                cost = line_cost('raw') - COST_COLLECTOR - COST_GEN / 2   # コンベアで回収機とつなぐ分は、すでに払っている
                cost = 0
            while s.money < cost:
                inc = max(income(s), 0.3)
                step = max(1, int((cost - s.money) / inc))
                step = min(step, 30)
                s.money += inc * step
                t += step
            s.money -= cost
            if kind == 'skill':
                s.lv[what] += 1
            elif kind == 'line':
                s.lines.append('raw')
        s.money += reward
        done_t[name] = t
    s.t = t
    first = {}
    milestones = {}
    marks = [0.25, 0.5, 1, 2, 4, 8, 12, 24]
    while s.t < hours * 3600:
        s.t += 1
        s.money += income(s)
        for _ in range(8):
            opts = []
            for c, d, a in options(s):
                if d > 1e-9:
                    opts.append((c / d, c, d, a))
            for k in ('Sorter', 'Bander', 'SortBander'):
                if can(s, k):
                    c, d = combo_option(s, k)
                    if d > 1e-9:
                        opts.append((c / d, c, d, ('combo', k)))
            if not opts:
                break
            opts.sort(key=lambda x: x[0])
            pb, c, d, a = opts[0]
            if s.money < c:
                break
            s.money -= c
            if a[0] == 'combo':
                s.lv[a[1]] += 1
                ty = best_line_type(s)
                s.lines[:] = [ty if o != ty else o for o in s.lines]
            else:
                apply(s, a)
            s.log.append((s.t, a, round(income(s), 2)))
        for h in marks:
            if s.t == int(h * 3600):
                milestones[h] = (round(income(s), 1), round(s.money), len(s.lines))
    return s, done_t, milestones, first


if __name__ == '__main__':
    s, done_t, ms, fb = run()
    print('ミッション完了 (分):')
    for k, v in done_t.items():
        print('  %-20s %5.1f' % (k, v / 60))
    
    print('時間ごとの収入 ($/s) と手持ち:')
    for h, (inc, mon, nl) in ms.items():
        print('  %5.2fh income=%7.1f money=%9d lines=%2d' % (h, inc, mon, nl))
    print('最終のスキル:', {k: v for k, v in s.lv.items() if v})
    print('列:', s.lines)
    # 全ジョーカーを見つけるまでの目安: 2000万枚の約91%を処理する時間
    print('終盤の収入 $/s', round(income(s), 1))
    for t,a,i in s.log[:60]: print('  %6.1f分 %s -> $%s/s' % (t/60, a, i))


def sorted_throughput(s):
    if not (s.lv['Generator'] and s.lv['Collector'] and s.lv['Conveyor']):
        return 0.0
    coll = 25 * (1 + 0.6 * s.lv['CollectorSpeed'])
    conv = (100 + 40 * s.lv['ConveyorSpeed']) / 9
    sor = 4 * (1 + 0.5 * s.lv['SorterSpeed'])
    return sum(min(coll, conv, sor) for ty in s.lines if ty != 'raw')


def run2(hours=40):
    """ミッションのあとは、買えるものを、安い順に買う (人が、買えるようになったものから買うイメージ)"""
    s, done_t, _, _ = run(0.0001)
    LINES_N[0] = len(s.lines)
    log = []
    marks = [0.25, 0.5, 1, 2, 4, 8, 12, 20, 30, 40]
    ms = {}
    maxed_t = {}
    t = s.t
    while t < hours * 3600:
        t += 1
        s.money += income(s)
        for _ in range(10):
            cands = []
            for k in S:
                if can(s, k):
                    cands.append((price(s, k), ('skill', k)))
            if len(s.lines) < MAX_LINES and s.lv['Generator'] and s.lv['Collector'] and s.lv['Conveyor']:
                cands.append((line_cost(best_line_type(s)), ('line', best_line_type(s))))
            ty = best_line_type(s)
            for i, o in enumerate(s.lines):
                if o != ty:
                    cands.append(((COST_SORTER if ty == 'sorted' else COST_SORTBANDER) * INFL ** i, ('convert', i)))
                    break
            if not cands:
                break
            cands.sort(key=lambda x: x[0])
            c, a = cands[0]
            if s.money < c:
                break
            s.money -= c
            if a[0] == 'line':
                s.lines.append(a[1]); LINES_N[0] = len(s.lines)
            elif a[0] == 'convert':
                s.lines[a[1]] = ty
            else:
                s.lv[a[1]] += 1
                if s.lv[a[1]] >= S[a[1]][2]:
                    maxed_t[a[1]] = t
            log.append((t, a))
        for h in marks:
            if t == int(h * 3600):
                ms[h] = (round(income(s), 1), round(s.money), len(s.lines), round(sorted_throughput(s), 1))
    return s, done_t, ms, maxed_t, log


if __name__ == '__main__' and len(sys.argv) > 5:
    s, done_t, ms, maxed, log = run2()
    print('== 安い順に買う ==')
    for h, v in ms.items():
        print('  %5.2fh income=$%7.1f/s bank=$%10d lines=%3d sortedCards/s=%6.1f' % (h, v[0], v[1], v[2], v[3]))
    print('スキルが最大になった時刻 (時間):')
    for k, v in sorted(maxed.items(), key=lambda kv: kv[1]):
        print('  %-16s %6.2f' % (k, v / 3600))
    print('最終の列数', len(s.lines), 'スキル', {k: v for k, v in s.lv.items() if v})
    thr = sorted_throughput(s) + 10
    print('全ジョーカー発見の目安 (2000万枚の約91%%を仕分け): %.1f 時間 (最終構成で)' % (20e6 * 0.91 / thr / 3600))
