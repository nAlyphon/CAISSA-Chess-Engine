# CAISSA 0.1.0 pilot results

The x64 MSVC 19.51 Release benchmark ran single-threaded on an AMD Ryzen 7 7735HS under Windows. Median speeds over three runs were 16.20 million nodes/s for initial-position perft depth five, 18.90 million nodes/s for Kiwipete perft depth four, and 451,090 nodes/s for initial-position search to depth four. The perft counts were 4,865,609 and 4,085,603. The depth-four search visited 16,047 nodes and recorded 902 transposition hits in 2,312 probes. See [measurements.json](measurements.json) for raw results and reproduction parameters.

The fixed-node aspiration ablation used eight positions and 18,000 nodes per mode. Neither policy uniquely agreed with the 108,000-node reference in any case. The exact paired p-value was 1.00. This pilot detected no benefit.

The neural network was trained for 14 epochs on 5,829 deduplicated training positions from self-play. It achieved held-out smooth-L1 loss of 0.10226 on 1,507 positions. Incremental and complete refresh agreed on 11,500 transitions. See [the training log](training.jsonl).

## Paired opening pilots

Each candidate faced classical CAISSA at 3,000 nodes per move with four openings played in both colors. Games capped after 110 plies beyond the opening counted as adjudicated draws.

| Candidate | Wins | Draws | Losses | Capped draws | Score |
|---|---:|---:|---:|---:|---:|
| [NNUE](pilot-neural/summary.json) | 2 | 4 | 2 | 3 | 50% |
| [Entropy](pilot-entropy/summary.json) | 1 | 6 | 1 | 1 | 50% |

Neither pilot recorded a forfeit. The paired bootstrap score interval for NNUE was [31.25%, 68.75%]. Every entropy opening pair averaged 50%, making its empirical interval degenerate. With four opening pairs, these estimates cannot support a strength or Elo claim. Individual PGNs are included in [pilot-neural](pilot-neural) and [pilot-entropy](pilot-entropy).
