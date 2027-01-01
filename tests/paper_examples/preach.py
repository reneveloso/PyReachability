# =============================================================================
# PReaCH
# Paper: docs/preach.pdf (arXiv:1404.4465v1) — page 6, "Figure 1" and page 7, "Figure 2"
# (the same graph).
#
# Vertices carry Figure 1's labels (the contraction order, 1..17); 0 is an isolated filler.
# Independent check: Figure 2's forward levels. By Lemma 2, L(u) >= L(v) implies that u does
# not reach v, which gives the negative queries; test_printed_indexes.py also recomputes the
# levels from the edges and checks that the labels are a valid contraction order.
#
# PAPER SLIP: Figure 2's BACKWARD level ellipses put 17 at -1 and 2 at -2, next to 10 and
# 9. But 2 -> 17 -> 10 -> 6 is a path of the figure, so by the paper's definition
# they are at -2 and -3. The backward levels are therefore not used here.
# =============================================================================
from _schema import PaperExample

FORWARD_LEVELS = [{1, 11, 7, 2}, {14, 13, 12, 9, 17}, {15, 8, 16, 10, 3}, {4, 5, 6}]
_L = {v: i for i, level in enumerate(FORWARD_LEVELS) for v in level}

EXAMPLE = PaperExample(
    method="preach",
    source="Merz & Sanders, ESA 2014 — PReaCH",
    figure="Figures 1–2, pp. 6–7 (arXiv version)",
    doi="10.1007/978-3-662-44777-2_58",
    num_nodes=18,
    edges=[
        (1, 14), (11, 14), (11, 13), (11, 12), (7, 9), (7, 17), (2, 17),
        (14, 15), (13, 8), (13, 4), (12, 16), (9, 16), (17, 10), (17, 3),
        (15, 4), (15, 5), (8, 5), (16, 6), (10, 6),
    ],
    queries=[
        (14, 6, False),  # Figure 1's s-t query: the circled search spaces never meet
    ] + [(u, v, False) for u in _L for v in _L if u != v and _L[u] >= _L[v]],
)
