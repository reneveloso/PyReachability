# =============================================================================
# FELINE
# Paper: docs/paper_166.pdf — page 4 (numbered 514), "Figure 2" and "Figure 3".
#
# Independent checks: the printed (X, Y) coordinates. By Theorem 1 a pair they do not
# dominate is unreachable, which gives the negative queries; test_printed_indexes.py also
# reruns Algorithm 1 from the printed X and must get the printed Y. Positives come from
# Figure 8's min-post intervals (nesting = tree path) and from the text.
# The edge f -> h rests on the drawing of Figure 2(A) alone: no printed value depends on it.
# Vertex mapping: a=0, b=1, c=2, d=3, e=4, f=5, g=6, h=7
# =============================================================================
from _schema import PaperExample

V = "abcdefgh"
COORDS = {"a": (1, 4), "b": (5, 1), "c": (2, 7), "d": (3, 6),
          "e": (4, 5), "f": (6, 3), "g": (8, 2), "h": (7, 8)}
MIN_POST = {"a": (1, 5), "b": (7, 9), "c": (1, 1), "d": (2, 2),      # Figure 8, p. 516
            "e": (3, 4), "f": (7, 7), "g": (8, 8), "h": (3, 3)}


def dominates(u, v):
    return COORDS[u][0] <= COORDS[v][0] and COORDS[u][1] <= COORDS[v][1]


def nested(u, v):
    return MIN_POST[u][0] <= MIN_POST[v][0] and MIN_POST[v][1] <= MIN_POST[u][1]


_PAIRS = [(i, j, u, v) for i, u in enumerate(V) for j, v in enumerate(V) if u != v]

EXAMPLE = PaperExample(
    method="feline",
    source="Veloso, Cerf, Meira Jr., Zaki, EDBT 2014 — Reachability Queries in Very Large Graphs",
    figure="Figures 2–3, p. 514 (min-post: Figure 8, p. 516)",
    doi="10.5441/002/edbt.2014.46",
    num_nodes=8,
    edges=[(V.index(u), V.index(v)) for u, v in
           ["ac", "ad", "ae", "bf", "bg", "ch", "eh", "fh"]],
    queries=[
        (0, 7, True),    # r(a, h)
        (1, 3, False),   # "d is not reachable from b"
        (3, 7, False),   # the false positive: i(d) <= i(h), yet d does not reach h
    ] + [(i, j, False) for i, j, u, v in _PAIRS if not dominates(u, v)]
    + [(i, j, True) for i, j, u, v in _PAIRS if nested(u, v)],
)
