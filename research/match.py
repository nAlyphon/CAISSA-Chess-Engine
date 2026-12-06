"""Run resumable paired games between UCI configurations and save PGN."""
import argparse
from datetime import date
import json
import math
from pathlib import Path
import random

import chess
import chess.engine
import chess.pgn


def configure(engine, label, network):
    if label == "Entropy":
        engine.configure({"Entropy":True})
    elif label == "NNUE":
        engine.configure({"EvalFile":str(network.resolve())})
        engine.configure({"EvalMode":"NNUE"})


def summary(rows, seed):
    raw = [row["score"] for row in rows]
    count = len(raw)
    mean = sum(raw) / count if count else 0
    pair_values = [(raw[i] + raw[i+1]) / 2 for i in range(0,count-1,2)]
    rng = random.Random(seed)
    interval = None
    if len(pair_values) >= 2:
        samples = sorted(sum(rng.choices(pair_values,k=len(pair_values))) / len(pair_values) for _ in range(3000))
        interval = [samples[75],samples[2924]]
    return {"games":count, "wins":raw.count(1), "draws":raw.count(.5), "losses":raw.count(0),
            "capped":sum(row["capped"] for row in rows), "score":mean, "paired_bootstrap_95":interval,
            "elo_difference":400 * math.log10(mean / (1 - mean)) if 0 < mean < 1 else None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("engine", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--opponent", type=Path)
    parser.add_argument("--mode", choices=["Entropy","NNUE","Classical"], default="Entropy")
    parser.add_argument("--network", type=Path)
    parser.add_argument("--nodes", type=int, default=240)
    parser.add_argument("--time", type=float)
    parser.add_argument("--pairs", type=int, default=4)
    parser.add_argument("--max-plies", type=int, default=72)
    parser.add_argument("--seed", type=int, default=771)
    args = parser.parse_args()
    if args.mode == "NNUE" and args.network is None:
        parser.error("--mode NNUE requires --network")
    args.out.mkdir(parents=True, exist_ok=True)
    config = {"mode":args.mode, "nodes":args.nodes, "time":args.time,
              "max_plies":args.max_plies, "seed":args.seed}
    metadata = args.out / "config.json"
    if metadata.exists() and json.loads(metadata.read_text()) != config:
        raise ValueError("Existing experiment has a different configuration")
    metadata.write_text(json.dumps(config,indent=2),encoding="utf-8")
    rng = random.Random(args.seed)
    reports = []
    with chess.engine.SimpleEngine.popen_uci(str(args.engine.resolve())) as base, \
            chess.engine.SimpleEngine.popen_uci(str((args.opponent or args.engine).resolve())) as candidate:
        configure(candidate,args.mode,args.network)
        for pair in range(args.pairs):
            opening = chess.Board()
            for _ in range(4):
                opening.push(rng.choice(sorted(opening.legal_moves,key=lambda m:m.uci())))
            for candidate_white in (True,False):
                case = args.out / f"{2*pair + (not candidate_white):03d}"
                record = case.with_suffix(".json")
                if record.exists():
                    reports.append(json.loads(record.read_text()))
                    continue
                board = opening.copy()
                game = chess.pgn.Game()
                game.headers.update({"Event":"CAISSA paired pilot", "Date":date.today().strftime("%Y.%m.%d"),
                                     "White":args.mode if candidate_white else "Classical",
                                     "Black":"Classical" if candidate_white else args.mode})
                current = game
                for move in opening.move_stack:
                    current = current.add_variation(move)
                forfeit = None
                for _ in range(args.max_plies):
                    if board.is_game_over(claim_draw=True):
                        break
                    use_candidate = board.turn == candidate_white
                    engine = candidate if use_candidate else base
                    limit = chess.engine.Limit(time=args.time) if args.time else chess.engine.Limit(nodes=args.nodes)
                    try:
                        action = engine.play(board,limit,game=game).move
                        if action not in board.legal_moves:
                            raise ValueError("Illegal or missing best move")
                    except (chess.engine.EngineError,TimeoutError,ValueError) as error:
                        forfeit = {"candidate":use_candidate,"error":str(error)}
                        break
                    board.push(action)
                    current = current.add_variation(action)
                actual = board.outcome(claim_draw=True)
                if forfeit:
                    score = 0 if forfeit["candidate"] else 1
                else:
                    score = .5 if actual is None or actual.winner is None else int(actual.winner == candidate_white)
                capped = actual is None and forfeit is None
                game.headers["Result"] = "1/2-1/2" if score == .5 else "1-0" if (score == 1) == candidate_white else "0-1"
                if capped:
                    game.headers["Termination"] = "Move cap (adjudicated draw)"
                data = {"score":score,"capped":capped,"forfeit":forfeit,"plies":len(board.move_stack)}
                case.with_suffix(".pgn").write_text(str(game)+"\n",encoding="utf-8")
                record.write_text(json.dumps(data),encoding="utf-8")
                reports.append(data)
                if forfeit:
                    break
            if reports and reports[-1]["forfeit"]:
                break
    result = {"config":config,**summary(reports,args.seed),"game_details":reports}
    (args.out/"summary.json").write_text(json.dumps(result,indent=2)+"\n",encoding="utf-8")
    print(json.dumps(result),flush=True)


if __name__ == "__main__":
    main()
