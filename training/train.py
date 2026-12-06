"""Train the CAISSA network on its independently generated self-play data."""
import argparse
import csv
import json
import random
from pathlib import Path

import torch
from torch import nn
from torch.utils.data import DataLoader, TensorDataset

WIDTH, FEATURES = 24, 5120


def features(fen):
    fields = fen.split()
    board = {}
    for y, row in enumerate(fields[0].split("/")):
        x = 0
        for symbol in row:
            if symbol.isdigit():
                x += int(symbol)
            else:
                board[(7 - y) * 8 + x] = symbol
                x += 1
    result = []
    for black, own_king in enumerate("Kk"):
        king = next(sq for sq, symbol in board.items() if symbol == own_king)
        mirror = 56 if black else 0
        relative = king ^ mirror
        bucket = 2 * (relative // 16) + (relative % 8 >= 4)
        indices = []
        for sq, symbol in board.items():
            if symbol.lower() == "k":
                continue
            group = (5 if symbol.islower() != bool(black) else 0) + "pnbrq".index(symbol.lower())
            indices.append((bucket * 10 + group) * 64 + (sq ^ mirror))
        result.append(indices + [FEATURES] * (30 - len(indices)))
    return result if fields[1] == "w" else result[::-1]


class Model(nn.Module):
    def __init__(self):
        super().__init__()
        self.features = nn.Embedding(FEATURES + 1, WIDTH, padding_idx=FEATURES)
        nn.init.normal_(self.features.weight, std=0.015)
        with torch.no_grad():
            self.features.weight[FEATURES].zero_()
        self.bias = nn.Parameter(torch.full((WIDTH,), 0.18))
        self.output = nn.Linear(2 * WIDTH, 1)

    def forward(self, indices):
        hidden = (self.features(indices).sum(dim=2) + self.bias).clamp(0, 1)
        return self.output(hidden.flatten(start_dim=1)).squeeze(1)


def export(model, name):
    def line(values, scale):
        quantized = (values.detach() * scale).round().int().flatten().tolist()
        if max(map(abs, quantized)) > (2_000_000_000 if scale == 8192 else 32767):
            raise ValueError("Weight exceeds the C++ format")
        return " ".join(map(str, quantized))

    with name.open("w", encoding="ascii", newline="\n") as f:
        f.write(f"CAISSA-NNUE 1 {WIDTH} {FEATURES}\n")
        f.write(line(model.bias, 64) + "\n")
        for row in model.features.weight[:FEATURES]:
            f.write(line(row, 64) + "\n")
        f.write(line(model.output.weight, 128) + "\n")
        f.write(line(model.output.bias, 8192) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data", type=Path)
    parser.add_argument("network", type=Path)
    parser.add_argument("--epochs", type=int, default=14)
    parser.add_argument("--seed", type=int, default=2026)
    args = parser.parse_args()
    torch.manual_seed(args.seed)
    torch.set_num_threads(2)
    with args.data.open(encoding="utf-8-sig") as file:
        rows = list(csv.DictReader(file))
    games = sorted({row["game"] for row in rows})
    if len(games) < 10:
        raise ValueError("Use at least ten games for a held-out split")
    random.Random(args.seed).shuffle(games)
    training = set(games[:len(games) * 8 // 10])
    seen = set()

    def split(use_training):
        inputs, targets = [], []
        for row in rows:
            if (row["game"] in training) != use_training:
                continue
            fen = row["fen"]
            identity = " ".join(fen.split()[:4])
            if identity in seen:
                continue
            seen.add(identity)
            sign = 1 if fen.split()[1] == "w" else -1
            teacher = min(6, max(-6, int(row["cp"]) / 600))
            mixed = teacher if not row["outcome"] else .95 * teacher + .05 * int(row["outcome"])
            inputs.append(features(fen))
            targets.append(sign * mixed)
        if not inputs:
            raise ValueError("Empty split")
        return torch.tensor(inputs, dtype=torch.long), torch.tensor(targets)

    x, y = split(True)
    xv, yv = split(False)
    batches = DataLoader(TensorDataset(x, y), batch_size=256, shuffle=True)
    model = Model()
    optimizer = torch.optim.AdamW(model.parameters(), lr=0.006)
    loss = nn.SmoothL1Loss()
    best = float("inf")
    args.network.parent.mkdir(parents=True, exist_ok=True)
    checkpoint = args.network.with_suffix(".pt")
    for epoch in range(args.epochs):
        for batch, target in batches:
            optimizer.zero_grad()
            loss(model(batch), target).backward()
            optimizer.step()
        with torch.no_grad():
            score = float(loss(model(xv), yv))
        print(json.dumps({"epoch":epoch+1, "validation_loss":score}), flush=True)
        if score < best:
            best = score
            torch.save(model.state_dict(), checkpoint)
    model.load_state_dict(torch.load(checkpoint, weights_only=True))
    export(model,args.network)
    print(json.dumps({"train_positions":len(x), "validation_positions":len(xv),
                      "validation_loss":best, "torch":str(torch.__version__), "seed":args.seed}), flush=True)


if __name__ == "__main__":
    main()
