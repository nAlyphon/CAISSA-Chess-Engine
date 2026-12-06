"""Reproduce the perft benchmarks and equal-node aspiration ablation."""
import argparse
import json
import math
import platform
import statistics
import subprocess
from pathlib import Path

POSITIONS = {
    "start": "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1",
    "kiwipete": "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1",
    "rook-endgame": "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1",
    "castling": "r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1",
    "promotion": "rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8",
    "development": "r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10",
    "mate-in-one": "7k/5Q2/6K1/8/8/8/8/8 w - - 0 1",
    "en-passant-pin": "k7/8/8/r4pPK/8/8/8/8 w - f6 0 2",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("engine", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--nodes", type=int, default=18000)
    parser.add_argument("--cpu", default=platform.processor())
    parser.add_argument("--compiler", default="unspecified")
    args = parser.parse_args()
    engine = args.engine.resolve(strict=True)

    def run(*options):
        return json.loads(subprocess.check_output([str(engine), *map(str,options)], text=True))

    workloads = [
        ("start-perft5", "perft", 5, "start"),
        ("kiwipete-perft4", "perft", 4, "kiwipete"),
        ("start-search4", "bench", 4, "start"),
    ]
    benchmarks = {}
    for label, mode, budget, position in workloads:
        rows = [run(mode,budget,POSITIONS[position]) for _ in range(3)]
        median = statistics.median(row["seconds"] for row in rows)
        benchmarks[label] = {"samples":rows, "median_seconds":median,
                             "median_nodes_per_second":rows[0]["nodes"] / median}

    cases = {}
    wins = [0,0]
    for name, fen in POSITIONS.items():
        baseline = run("research",args.nodes,fen)
        entropy = run("research",args.nodes,fen,"entropy")
        reference = run("research",args.nodes*6,fen)
        match = [baseline["move"] == reference["move"], entropy["move"] == reference["move"]]
        if match[0] != match[1]:
            wins[0 if match[0] else 1] += 1
        cases[name] = {"fen":fen, "baseline":baseline, "entropy":entropy, "deeper_reference":reference}
    pairs = sum(wins)
    p_value = min(1.0, 2 * sum(math.comb(pairs,k) for k in range(min(wins)+1)) / 2**pairs)
    report = {"environment":{"os":platform.platform(), "cpu":args.cpu,
              "compiler":args.compiler, "configuration":"CMake Release", "search_threads":1},
              "benchmarks":benchmarks, "equal_node_budget":args.nodes,
              "ablation":{"positions":cases, "baseline_only_agreement":wins[0],
                          "entropy_only_agreement":wins[1], "exact_paired_p":p_value}}
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(report,indent=2,allow_nan=False) + "\n", encoding="utf-8")
    for label, row in benchmarks.items():
        print(f"{label}: {row['median_nodes_per_second']:,.0f} nodes/sec median")
    print(f"Discordant agreements (baseline / entropy): {wins}. Exact paired p: {p_value:.4f}")


if __name__ == "__main__":
    main()
