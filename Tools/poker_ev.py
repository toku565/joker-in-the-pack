import random
from collections import Counter

BONUS = {'TwoPair': 1, 'Trips': 2, 'Straight': 3, 'Flush': 4, 'FullHouse': 6, 'Quads': 10, 'StrFlush': 25, 'Royal': 50}
rng = random.Random(1)


def best(cards):
    """cards: list of (rank, suit). 返り値: (役名 or None, 使うカードの添字)"""
    n = len(cards)
    ranks = Counter(c[0] for c in cards)
    suits = Counter(c[1] for c in cards)
    idx_by_rank = {}
    for i, c in enumerate(cards):
        idx_by_rank.setdefault(c[0], []).append(i)
    # フラッシュ・ストレート (5枚以上)
    flush_suit = next((s for s, k in suits.items() if k >= 5), None)
    if n >= 5:
        def straight_of(idx_list):
            rs = {}
            for i in idx_list:
                rs.setdefault(cards[i][0], i)
            for hi in range(14, 4, -1):
                need = [hi - k for k in range(5)]
                need = [1 if r == 0 else r for r in need]
                # A は 14 としても 1 としても
                seq = []
                ok = True
                for r in need:
                    key = r if r in rs else (14 if r == 1 and 14 in rs else None)
                    if key is None and r == 14 and 1 in rs:
                        key = 1
                    if key is None or key not in rs:
                        ok = False
                        break
                    seq.append(rs[key])
                if ok:
                    return hi, seq
            return None
        if flush_suit is not None:
            fi = [i for i, c in enumerate(cards) if c[1] == flush_suit]
            st = straight_of(fi)
            if st:
                return ('Royal' if st[0] == 14 else 'StrFlush'), st[1]
        quad = [r for r, k in ranks.items() if k >= 4]
        if quad:
            return 'Quads', idx_by_rank[quad[0]][:4]
        trips = sorted([r for r, k in ranks.items() if k >= 3], reverse=True)
        pairs = sorted([r for r, k in ranks.items() if k >= 2 and r not in trips[:1]], reverse=True)
        if trips and (pairs or len(trips) > 1):
            p = pairs[0] if pairs else trips[1]
            return 'FullHouse', idx_by_rank[trips[0]][:3] + idx_by_rank[p][:2]
        if flush_suit is not None:
            fi = [i for i, c in enumerate(cards) if c[1] == flush_suit][:5]
            return 'Flush', fi
        st = straight_of(range(n))
        if st:
            return 'Straight', st[1]
    else:
        quad = [r for r, k in ranks.items() if k >= 4]
        if quad:
            return 'Quads', idx_by_rank[quad[0]][:4]
    trips = [r for r, k in ranks.items() if k >= 3]
    if trips:
        return 'Trips', idx_by_rank[trips[0]][:3]
    pairs = [r for r, k in ranks.items() if k >= 2]
    if len(pairs) >= 2:
        return 'TwoPair', idx_by_rank[pairs[0]][:2] + idx_by_rank[pairs[1]][:2]
    return None, []


def ev_per_pick(N, picks=600000):
    hand = []
    total = 0.0
    for _ in range(picks):
        hand.append((rng.randint(2, 14), rng.randint(0, 3)))
        if len(hand) < N:
            continue
        name, used = best(hand)
        if name is None:
            hand = []
            continue
        total += BONUS[name]
        for i in sorted(used, reverse=True):
            hand.pop(i)
    return total / picks


for N in (3, 4, 5, 6, 7):
    print(N, round(ev_per_pick(N), 3))
