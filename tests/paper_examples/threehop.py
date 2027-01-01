# =============================================================================
# 3-Hop — the chain-decomposition running example
# Paper: docs/3-hop.pdf — page 4 (numbered 816), "Figure 2"; labels from page 10
# (numbered 822), "Figure 7".
#
# Vertices keep the paper's 1-based numbers; vertex 0 is an isolated filler.
# The dotted arrow 13 -> 14 is NOT an edge (the caption says so: it is inferred).
#
# Independent check: Figure 7's 3-hop labels. u reaches v when an entry point recorded at
# or after u on u's chain precedes an exit point recorded at or before v on v's chain.
#
# PAPER SLIP: Figure 7 prints o:{19} on vertex 14, while Section 4 (same page) says the
# algorithm adds 9 to Lout(4), Lout(14) and Lin(19). With {19} the labels miss the pair
# 14 -> 9, which is an edge of the graph; with {9} they give the exact closure. We follow
# the text.
# =============================================================================
from _schema import PaperExample

CHAINS = [[1, 2, 3, 4, 5], [6, 7, 8, 9], [10, 11, 12, 13, 14, 15], [16, 17, 18, 19, 20]]
LOUT = {1: {10}, 3: {6}, 4: {9}, 5: {15}, 13: {18}, 14: {9}, 18: {8, 14}}
LIN = {8: {18}, 12: {7}, 17: {11}, 18: {7, 13}, 19: {9}}
_CHAIN = {v: c for c in CHAINS for v in c}


def printed_labels_say(u, v):
    entries = {x for w in _CHAIN[u] if w >= u for x in LOUT.get(w, set()) | {w}}
    exits = {y for w in _CHAIN[v] if w <= v for y in LIN.get(w, set()) | {w}}
    return any(_CHAIN[x] is _CHAIN[y] and x <= y for x in entries for y in exits)


EXAMPLE = PaperExample(
    method="3hop",
    source="Jin, Xiang, Ruan, Fuhry, SIGMOD 2009 — 3-HOP",
    figure="Figure 2, p. 816 (labels: Figure 7, p. 822)",
    doi="10.1145/1559845.1559930",
    num_nodes=21,
    edges=[
        (1, 2), (1, 10), (2, 3), (2, 8), (3, 4), (3, 6), (4, 5), (4, 9), (5, 15),
        (6, 7), (7, 8), (7, 12), (8, 9), (9, 19),
        (10, 11), (11, 12), (11, 17), (12, 13), (13, 18), (14, 9), (14, 15),
        (16, 17), (17, 18), (18, 8), (18, 14), (18, 19), (19, 20),
    ],
    queries=[
        (6, 19, True),   # Section 2.2: "we say 6 can reach 19"
        (2, 20, True),   # Section 5.1: "whether u = 2 can reach v = 20"
    ] + [(u, v, printed_labels_say(u, v)) for u in _CHAIN for v in _CHAIN if u != v],
)
