"""Compare CAISSA with the separately installed python-chess reference."""
import random
import subprocess
import sys

import chess


def main(executable):
    rng = random.Random(1689)
    positions = 0
    with subprocess.Popen([executable, "moves-stdin"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          text=True) as engine:
        for _ in range(32):
            board = chess.Board()
            for _ in range(72):
                fen = board.fen(en_passant="fen")
                engine.stdin.write(fen + "\n")
                engine.stdin.flush()
                actual = set(engine.stdout.readline().split())
                reference = sorted(move.uci() for move in board.legal_moves)
                assert actual == set(reference), (fen, actual - set(reference), set(reference) - actual)
                positions += 1
                if not reference:
                    break
                board.push_uci(rng.choice(reference))
        engine.stdin.close()
        assert engine.wait(timeout=10) == 0
    print(f"Differential move generation passed on {positions} positions")


if __name__ == "__main__":
    main(sys.argv[1])
