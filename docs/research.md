# Research methods and limitations

## Chess state and search

Twelve piece bitboards and two side occupancies coexist with a 64-byte mailbox. A move occupies two bytes. Zobrist updates xor changed squares, side, rights, and an en-passant file only when the capture is legal. The undo record preserves the captured piece and relevant game state. Move generation removes moves that leave the king attacked and restricts double-check evasions to king moves. Deterministic sliding magic keys are verified during initialization; a portable occupancy index provides a bounded-search fallback. Dead-position detection covers bare kings, a single minor piece, and bishops confined to one square color.

Search checks mate and stalemate before automatic draw tests. Current-position threefold and fifty-move draws enter the search as claimable zero-score alternatives. The API does not expose a draw-claim command or model tournament claims based on an announced future move. Game history predating a supplied FEN is unavailable.

Search uses iterative deepening and PVS with selective quiescence. Root candidates are searched to comparable scores for MultiPV and entropy; narrow aspiration windows are re-searched when they fail. The four-entry bucket table stores a full 64-bit context key, depth, bound, move and generation. Scores are normalized for mate distance. The TT context incorporates reversible history and the halfmove count. One worker owns the table and search state; the UCI reader can interrupt it using an atomic flag. No shared search-table concurrency is implemented.

Move ordering uses transposition hints, MVV–LVA, two killer moves per ply and bounded main history. Optional LMR and bounded check extensions are off by default. Mate-distance pruning is built into search. Null-move pruning, late-move pruning, futility variants, razoring, ProbCut, singular extensions, internal iterative reductions, SEE, capture or continuation histories, countermoves and a pawn hash table are outstanding. Pawn evaluation includes doubled, isolated, connected and passed features. The evaluator also uses material, central control, bishop pair, mobility, rook files, a king shield and a tapered placement score. Texel tuning and richer threats, backward pawns, outposts and endgame terms are outstanding.

## Neural network

The model has 5,120 sparse inputs per perspective, using eight own-king buckets, ten non-king piece/color categories and 64 squares. A shared 24-unit clipped layer is updated by piece deltas. A king-bucket change refreshes the affected perspective. The output reads the moving side first. Integer scales are 64 and 128, and inference is scalar. Training data come from 160 seeded games with the handcrafted evaluator as a teacher; only completed games contribute outcome labels. The training/validation split is by game with exact-position deduplication. No independent external training data or held-out playing-strength set was used.

## Experiments and interpretation

The benchmark runs three fresh processes per workload, reports a median, and stores raw timings. Perft timing excludes attack-table initialization; search timings include table allocation. NPS is workload-specific. TT probes, hits, and cutoffs reflect the measured root search. CPU profiling, separate inference throughput, memory measurement, and scaling are outstanding.

Root scores from completed iterations are converted to probabilities with a numerically stable softmax at 80 centipawns. Forced mates are represented by mate-distance scores far outside the normal evaluation range. Shannon and order-two Rényi entropy summarize uncertainty. KL compares adjacent completed distributions aligned by move identity. Entropy mode widens the next aspiration window when uncertainty is higher, and adjusts the soft clock boundary under a time control. It does not redistribute search among principal variations or train a policy. The equal-node experiment tests the aspiration policy at matching node caps. Agreement with a larger search is a proxy, not a correctness oracle. The paired test uses an exact binomial test over discordant agreements.

The tournament driver pairs openings with color reversal, accepts fixed nodes or fixed move time, writes PGN, allows resumption, records forfeits and reports a paired bootstrap interval and descriptive logistic Elo difference when finite. At the move cap, unresolved games are explicitly adjudicated draws. The pilots have no external opponents and no absolute rating interpretation. SPRT, externally calibrated opponents, separation of tournament pools and strength claims require larger experiments.

The dashboard replays measured traces, shows root legal moves, overlays square control, and compares nodes, scores, entropy and TT behavior. It is an offline report viewer. Freeform FEN/PGN analysis, an embedded engine, full search trees, neural attribution and live time-series analysis are future work.

References include the [FIDE Laws of Chess](https://handbook.fide.com/chapter/e012023), the [published perft fixtures](https://www.chessprogramming.org/Perft_Results), and the [UCI specification](https://backscattering.de/chess/uci/).
