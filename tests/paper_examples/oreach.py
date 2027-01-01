# =============================================================================
# O'Reach
# Paper: docs/oreach.pdf — page 7, "Figure 1(b)", the rightmost of its three orderings (the
# other two are the same 6-vertex path).
#
# The paper does not name the vertices, so each one is its position from top to bottom,
# which is its topological index tau.
# Independent check: the printed ranges [tau, tau_H] (brackets) and [tau, tau_X] (braces).
# Observations T1–T3 decide some pairs from those ranges alone; the pairs they leave open
# are not listed as queries. This is a small figure: it exercises the method's answers, not
# its supportive vertices.
# =============================================================================
from _schema import PaperExample

TAU_H = [1, 1, 5, 5, 4, 5]
TAU_X = [5, 5, 5, 5, 4, 5]


def observations(s, t):
    """T1/T3: reachable; T2, or t before s: not reachable; None: undecided."""
    if t < s or t > TAU_X[s]:
        return False
    if t <= TAU_H[s] or t == TAU_X[s]:
        return True
    return None


EXAMPLE = PaperExample(
    method="oreach",
    source="Hanauer, Schulz, Trummer, ACM JEA 2022 — O'Reach",
    figure="Figure 1(b), right, p. 7",
    doi="10.1145/3556540",
    num_nodes=6,
    edges=[(0, 1), (1, 3), (2, 3), (3, 4), (3, 5)],
    queries=[(s, t, observations(s, t)) for s in range(6) for t in range(6)
             if s != t and observations(s, t) is not None],
)
