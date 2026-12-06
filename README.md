# CAISSA Chess Engine

CAISSA is an independent C++20 engine for offline chess analysis and reproducible search research. It combines a legal move generator, classical alpha–beta search, an optional trained incremental neural evaluator, and an experimental entropy-aware policy. The default evaluator is handcrafted.

[![Verification](https://github.com/nAlyphon/CAISSA-Chess-Engine/actions/workflows/ci.yml/badge.svg)](https://github.com/nAlyphon/CAISSA-Chess-Engine/actions/workflows/ci.yml)

```mermaid
flowchart LR
    U[UCI client] --> L[Search limits and options]
    L --> S[Iterative deepening and PVS]
    S --> B[Bitboards and legal moves]
    S --> T[Transposition table]
    S --> E[Classical or incremental NNUE evaluation]
    S --> H[Root distribution and entropy]
    H --> S
    S --> R[Reproducible reports]
```

## Build and verification

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Windows Visual Studio builds place the executable in build/Release/caissa.exe. Single-configuration generators normally place it in build/caissa. Python 3 enables the UCI test. Install optional research dependencies separately:

```sh
python -m pip install python-chess==1.999
python tests/differential.py build/caissa
```

## UCI

Launch the executable with no arguments, register it in a UCI client, or enter these commands interactively:

```text
uci
isready
setoption name MultiPV value 3
position startpos moves e2e4 e7e5
go depth 4
```

Wait for bestmove before starting the next search. Options include Hash (MiB), MultiPV, EvalFile, EvalMode, Entropy, EntropyTemperature, LMR, CheckExtension, Aspiration, and Ponder. Searches support depth, node and move-time limits, clocks with increments and moves-to-go, root move restrictions, and asynchronous interruption.

To try the trained pilot network, set EvalFile to the full path of networks/caissa-pilot-v1.txt, then set EvalMode to NNUE. Classical remains the default. The current pondering implementation holds its result until stop or ponderhit. On ponderhit it returns the best completed result immediately.

## Research and measurements

```sh
build/caissa perft 5
build/caissa bench 4
python research/run.py build/caissa reports/measurements.json
python research/match.py build/caissa runs/entropy --mode Entropy --nodes 3000 --pairs 4 --max-plies 110
python research/match.py build/caissa runs/neural --mode NNUE --network networks/caissa-pilot-v1.txt --nodes 3000 --pairs 4 --max-plies 110
python research/dashboard.py reports/measurements.json docs/index.html
```

The [measurements](reports/measurements.json) record hardware, compiler, perft and search timings, equal-node comparisons, and transposition statistics. The [results summary](reports/RESULTS.md) links to the match records. Open the [live dashboard](https://nalyphon.github.io/CAISSA-Chess-Engine/) or download its [standalone HTML](docs/index.html) to replay actual principal variations and inspect square control and search statistics. The [paper PDF](paper/caissa.pdf) and [LaTeX source](paper/caissa.tex) give the mathematical and experimental context. See the [research notes](docs/research.md) for limitations.

## Train the pilot network

```sh
python -m pip install torch --index-url https://download.pytorch.org/whl/cpu
mkdir -p runs
build/caissa dataset 160 2026 > runs/selfplay.csv
python training/train.py runs/selfplay.csv networks/caissa-pilot-v1.txt --epochs 14 --seed 2026
build/caissa verify-network networks/caissa-pilot-v1.txt
```

The data generator plays seeded games with CAISSA's own classical evaluation. The trainer splits by game, removes exact position overlap, records held-out loss, saves a floating-point checkpoint and exports the best held-out epoch in the engine's integer format. The experiment is small and the resulting model is intended for integration and research, with no established strength advantage.

## Scope and next milestones

CAISSA supports standard chess and is intended for education, offline analysis and authorized engine competition. Multi-threaded search, tablebases, BMI2/PEXT and explicit SIMD backends, PGO, rated external tournaments, live browser search, WebAssembly, full PGN import, and Lichess integration are future work. See the [limitations and methodology](docs/research.md) for a precise feature inventory.

Original code and the self-play-trained pilot network are provided under the [MIT License](LICENSE). The optional python-chess reference used for verification and experiment tooling is separately installed and is not included in this repository. No existing engine implementation or network was copied.
