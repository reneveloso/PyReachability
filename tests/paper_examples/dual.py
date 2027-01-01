# =============================================================================
# Dual Labeling
# Paper: docs/Dual_Labeling_Answering_Graph_Reachability_Queries_in_Constant_Time.pdf —
# page 4, "Figure 1" (input graph) and "Figure 2" (interval labels).
#
# The figure names only x, y, u, v, w, so each vertex is identified by the START of its
# printed interval: x=1, w=3, y=6, v=8, u=9.
# Independent check: Theorem 1 over the printed intervals and the printed transitive link
# table. Node [a,b) reaches node [c,d) iff c is in [a,b), or some link i -> [j,k) has i in
# [a,b) and c in [j,k).
# =============================================================================
from _schema import PaperExample

END = {0: 11, 1: 5, 2: 5, 3: 4, 4: 5, 5: 11, 6: 9, 7: 8, 8: 9, 9: 11, 10: 11}
LINKS = [(9, 6, 9), (7, 1, 5), (9, 1, 5)]      # the printed transitive link table


def printed_labels_say(a, c):
    return a <= c < END[a] or any(a <= i < END[a] and j <= c < k for i, j, k in LINKS)


EXAMPLE = PaperExample(
    method="dual",
    source="Wang, He, Yang, Yu, Yu, ICDE 2006 — Dual Labeling",
    figure="Figures 1–2, p. 4",
    doi="10.1109/ICDE.2006.53",
    num_nodes=11,
    edges=[
        (0, 1), (0, 5), (1, 2), (2, 3), (2, 4), (5, 6), (5, 9), (6, 7), (6, 8), (9, 10),
        (9, 6), (7, 1),                        # the two non-tree edges
    ],
    queries=[
        (9, 8, True),    # "the path from u to v involves the non-tree edge 9 -> [6,9)"
        (9, 3, True),    # "the path from u to w involves two non-tree edges"
    ] + [(a, c, printed_labels_say(a, c)) for a in END for c in END if a != c],
)
