# =============================================================================
# Path-Tree
# Paper: docs/path-tree.pdf — page 9 (numbered 7:9), "Fig. 2(a)"; labels from page 15
# (numbered 7:15), "Fig. 6".
#
# Vertices keep the paper's 1-based numbers; vertex 0 is an isolated filler.
# Independent checks: (1) Lemma 4 over the printed X labels and path intervals. It covers
# the path-tree only, a subgraph of G, so it yields positives and never negatives.
# (2) Section 2.3 states what path P1 needs to record about path P2: "vertex 4 for vertices
# 1 and 3 and vertex 11 for vertices 6 and 13", 13 being the last that reaches P2.
# That gives exact answers, negatives included, for every pair in P1 x P2.
# (3) The edge lists of Section 2.2 and Fig. 3, compared in test_printed_indexes.py.
# =============================================================================
from _schema import PaperExample

PATHS = [[1, 3, 6, 13, 14, 15], [2, 4, 7, 10, 11], [5, 8], [9, 12]]   # P1..P4, Section 2.1
X = {1: 1, 3: 2, 2: 3, 5: 4, 9: 5, 4: 6, 8: 7, 7: 8, 6: 9, 13: 10, 10: 11, 12: 12,
     11: 13, 14: 14, 15: 15}                                          # Fig. 6(a)
INTERVAL = [(1, 1), (1, 3), (2, 2), (1, 4)]                           # Fig. 6(c), P1..P4
_I = {v: INTERVAL[p] for p, path in enumerate(PATHS) for v in path}
FIRST_IN_P2 = {1: 4, 3: 4, 6: 11, 13: 11, 14: None, 15: None}


def path_tree_reaches(u, v):
    return X[u] <= X[v] and _I[u][0] <= _I[v][0] and _I[v][1] <= _I[u][1]


EXAMPLE = PaperExample(
    method="pathtree",
    source="Jin, Ruan, Xiang, Wang, ACM TODS 2011 — Path-Tree",
    figure="Fig. 2(a), p. 7:9 (labels: Fig. 6, p. 7:15)",
    doi="10.1145/1929934.1929941",
    num_nodes=16,
    edges=[
        (1, 3), (1, 4), (1, 5), (1, 7), (2, 4), (2, 5), (3, 4), (3, 6), (3, 7),
        (4, 6), (4, 7), (4, 8), (5, 8), (5, 9), (6, 13), (7, 6), (7, 10), (7, 14),
        (8, 10), (8, 11), (9, 4), (9, 8), (9, 10), (9, 12), (10, 11), (10, 13), (10, 14),
        (11, 14), (11, 15), (12, 11), (13, 11), (13, 14), (14, 15),
    ],
    queries=[(u, v, True) for u in X for v in X if u != v and path_tree_reaches(u, v)]
    + [(u, v, first is not None and v in PATHS[1][PATHS[1].index(first):])
       for u, first in FIRST_IN_P2.items() for v in PATHS[1]],
)
