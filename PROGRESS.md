# Implementation and verification record

Version 0.1.0. The original build plan defines stages S0–S15. The integrated implementation was completed locally with the following verified components.

| Stage | Status | Evidence in this repository |
|---|---|---|
| S0 | Complete | Git repository, inherited data/credential ignores, MIT license, pinned dependencies and hygiene tool |
| S1–S3 | Complete | Version-one configuration and CSV adapter, deterministic generator, as-of factor forecasts, risk model and costs |
| S4 | Complete | Long/short lot book, disposal policies and cash/tax ledger |
| S5–S6 | Complete | Single-period constrained QP, daily simulation, CLI, reports and invariants |
| S7–S11 | Complete | Tax-aware relaxation and sign fixing, wash-sale handling, investor types, calibration, liquidation, local UI and paired scenarios |
| S12 | Complete with diagnostic differences recorded | Known-answer tests, four scenario snapshots, data and matched-engine comparison tools, divergent numerical paths documented |
| S13 | Complete with diagnostic differences recorded | Three trials per size/mode, timed shared inputs, outcome-checked benchmark table |
| S14 | Complete | Model and walkthrough, screenshots, editable diagrams, public-repository hygiene and local version history |
| S15 | Optional future research | Grid experiments and longer-horizon extensions |

## Implementation decisions

- The Python CVXPY/Clarabel reference and explicitly assembled sparse OSQP backend are both available. OSQP uses the same variable and row ordering as native C++, enabling paired numerical verification.
- The complete ordered disposal batch is reserved before applying the backward wash rule. Only shares remaining after the disposal are eligible for replacement matching, avoiding unstable cascades from reordering lots during execution.
- The optimizer's conservative lookback flags and two-stage sign heuristic follow the shared mathematical specification. Larger experiments display numerical path differences and failed-hold diagnostics. See [divergence note](docs/divergence_note.md).
- The common CSV contract accepts weekday market calendars with actual holidays. Fixed-share benchmark assumptions and the supported corporate-action scope are described in the model documentation.
- The project was delivered in integrated local commits. Synthetic snapshots are generated current-version regression checks; independently derived numerical expectations are tested separately.
- Publicly tracked files use synthetic examples. Local data, private adapter materials and report outputs are ignored by Git.
- The MIT copyright line was completed for publication.

## Review record

The known-answer tests cover random numbers, synthetic values, the closed-form portfolio solution, tax-aware lot swaps and short covers, lot ordering, holding terms, dividends and forward, partial, backward and short-side wash cases. Full backtests exercise the cash identity, feasibility residuals, determinism, benchmark replication, final liquidation, tracking-error calibration, the six-seed loss sanity experiment and four golden scenario summaries.

The direct OSQP comparisons passed all specified levels on the checked tiny and small synthetic runs using common inputs. Independent Clarabel paths and the larger timing experiments have documented differences. These are research simulations with the model assumptions stated in the documentation.

Review the tax-model assumptions and recorded solver diagnostics before drawing research conclusions.

C++20 calendar operations use the standard chrono civil-date conversion. The seeded dates and closed-form tests verify the shared day convention.

## Local release verification (2026-12-20)

- Core commit: 3d10400
- Documentation commit: e93984a
- Full local doctest suite: 16 cases; both CTest labels passed; hygiene/comparison-tool unit tests and API smoke test passed.
- Fresh local clone: CMake configured and built the C++20 Release targets from pinned source dependencies. Fast CTest label, UI API smoke test and repository hygiene passed. The pinned third-party dependencies emit CMake compatibility warnings under the latest installed toolchain.

## Changes after version 0.1.0 (2026-12-21): bringing the engine up to date with the Python sister project

Decisions, in the order they were made:

1. **Beta band and industry limit.** Both inputs already existed with the defaults asked for: `exposure.beta_tol` 0.05 (portfolio beta within 0.05 of the benchmark's own beta, so 0.95 to 1.05 when that beta is 1.00) and `exposure.sector_active_max` 0.05 (each industry within 5% of its benchmark weight). The model was not changed. New: a `limits_check` block in `summary.json` and a `limits_check.csv` table with the benchmark beta, the portfolio beta, their gap and the largest industry gap after every rebalance, with tests. The Python project reports the same thing (same key and column names) in its monthly engine only; here it is in the daily engine too, because the daily engine was the only one at the time. A gap more than 1e-5 past its limit counts as outside it, as in Python.
2. **Required book sizes** (`exposure.book_rule`, default `required`, same key, default and labels as Python). The long and short books are held at their set size with a shortfall cost of 10 per unit of NAV; `ceiling` keeps the version 0.1.0 behaviour. Ported with the same side rule for flat stocks (`src/book.cpp`), the same 5-per-unit penalty on holdings marked to be sold to free room, the same up-front warning when position limits are too small, the same "book is short of the required" warning and `counts.book_short`. The QP adds two shortfall variables after the financing variable and two rows after the financing row, the same order as Python's OSQP backend. A required book whose long minus short lies outside the net limits is rejected when the configuration is read.
3. **Full sales.** A target worth under $1 (or a millionth of NAV) is zero, and a position going to zero is sold in full, every lot, with no rounding residue.
4. **Long-term-only investors** net short-term gains and losses within each calendar year; only a net short-term loss is valued at the long-term rate. The optimizer's lot rates use the year-to-date net. A wash sale that disallows a loss reverses it in the year of the original sale. The ledger has `realize` and `capital_tax_on` as in Python; loss records no longer store a rate.
5. **Stage-2 rounding margin** is relative, $10^{-7}\max(1,|F_1|)$, through a small `breaks_bound` function that is tested directly (C++ cannot swap the solver inside a test the way the Python test does).
6. **Turnover limit lift.** When a rebalance fails only because of the turnover limit, it is solved again without that limit for that rebalance and the warning says "turnover limit lifted to bring the portfolio back inside its limits". The constraint check of that rebalance then ignores the turnover limit. Python added this with its monthly engine and it applies to both engines there too.
7. **Warnings** are joined with "; " as in Python (the tracking-error-cap warning used to be appended with a space).
8. **Tests.** New `tests/books.cpp` ports the Python book, full-sale and netting tests with the same hand-calculated amounts. The replication test now holds a 100/0 book, as in Python, and sets `solver.eps` to 1e-10: with required-book rows OSQP stops at 2.46e-6 tracking error at the default 1e-8 (Python's OSQP backend gives the same 2.4634e-6), and reaches 1.5e-8 at 1e-10. The test threshold (1e-6) is unchanged. The calibration test holds a 100/0 book, as in Python.
9. **Snapshots** were regenerated with the C++ engine (they are this engine's regression values, not Python's). The 250/150 example has the wider position limits Python uses (15% long, 10% short). The C++ snapshots differ from Python's Clarabel snapshots, as before; a run of Python's OSQP backend on the same data gives the same first weights and stays within 2e-6 until the stage-2 sign choice flips on one asset (rebalance 8 of 36 for 250/150, 25 of 36 for the base case). The C++ 250/150 snapshot has one failed rebalance and lifts the turnover limit twice; Python's OSQP backend also lifts it twice on that path.
