# =============================================================================
# Optimal Chain Cover (Chen & Chen)
# Paper: docs/An_Efficient_Algorithm_for_Answering_Graph_Reachability_Queries.pdf —
# page 3 (numbered 895), "Fig. 1".
#
# Independent checks: Fig. 2 prints the children of each vertex by level (used in
# test_printed_indexes.py), and Fig. 1(c) the chain encoding. On chain i, vertex (i, j)
# reaches everything after position j, and on chain x everything from position j_x on.
#
# PAPER SLIPS: Fig. 1(c) prints (1,_) for g, i.e. "g reaches nothing on chain 1", but
# g -> h -> e is a path of Fig. 1(a) and h's own label is (1,3). Labels being merged upwards
# from the children, g's must be (1,3) too. Fig. 2 prints C3(a) = {c}; the level-3 child of
# a is b, and c (level 2) belongs to C2(a).
# Vertex mapping: a=0, b=1, c=2, d=3, e=4, f=5, g=6, h=7, i=8
# =============================================================================
from _schema import PaperExample

V = "abcdefghi"
CHAINS = ["ace", "fbd", "ghi"]
ENTRY = {   # vertex -> {chain: first reachable position}; "_" omitted
    "a": {2: 2, 3: 3}, "c": {2: 3}, "e": {},
    "f": {1: 2, 3: 3}, "b": {1: 2, 3: 3}, "d": {},
    "g": {1: 3, 2: 3},               # printed (1,_)(2,3): see PAPER SLIPS
    "h": {1: 3}, "i": {},
}
_POS = {v: (x, y) for x, chain in enumerate(CHAINS, 1) for y, v in enumerate(chain, 1)}


def printed_labels_say(u, v):
    (i, j), (x, y) = _POS[u], _POS[v]
    return y > j if x == i else y >= ENTRY[u].get(x, 99)


EXAMPLE = PaperExample(
    method="optchain",
    source="Chen & Chen, ICDE 2008 — An Efficient Algorithm for Answering Graph Reachability Queries",
    figure="Fig. 1, p. 895",
    doi="10.1109/ICDE.2008.4497498",
    num_nodes=9,
    edges=[(V.index(u), V.index(v)) for u, v in
           ["ab", "ac", "bc", "bi", "cd", "ce", "fb", "gd", "gh", "he", "hi"]],
    queries=[(i, j, printed_labels_say(u, v))
             for i, u in enumerate(V) for j, v in enumerate(V) if u != v],
)
