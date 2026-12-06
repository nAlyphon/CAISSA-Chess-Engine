"""Export an offline viewer of actual CAISSA search reports and legal PVs."""
import json
import sys
from pathlib import Path

import chess


def frame(board, last=None):
    attacks = [[sum(len(board.attackers(color,square)) for color in [chess.WHITE,chess.BLACK])]
               for square in chess.SQUARES]
    return {"board":board.board_fen(),"last":last,"fen":board.fen(),
            "control":[value[0] for value in attacks]}


def generate(report_path, output):
    report = json.loads(report_path.read_text(encoding="utf-8-sig"))
    for data in report["ablation"]["positions"].values():
        root = chess.Board(data["fen"])
        data["legal"] = sorted(move.uci() for move in root.legal_moves)
        for variant in ["baseline","entropy","deeper_reference"]:
            board = root.copy()
            trace = [frame(board)]
            for move in data[variant]["pv"]:
                board.push_uci(move)
                trace.append(frame(board,move))
            data[variant]["frames"] = trace
    template = Path(__file__).with_name("dashboard.html").read_text(encoding="utf-8")
    output.parent.mkdir(exist_ok=True,parents=True)
    safe_data = json.dumps(report,ensure_ascii=True,separators=(",",":")).replace("<","\\u003c")
    output.write_text(template.replace("/*DATA*/",safe_data),encoding="utf-8")


if __name__ == "__main__":
    generate(Path(sys.argv[1]),Path(sys.argv[2]))
