# Implementation and verification record

Version 0.1.0. The original build plan defines stages S0â€“S15. The integrated implementation was completed locally with the following verified components.

| Stage | Status | Evidence in this repository |
|---|---|---|
| S0 | Complete | Git repository, inherited data/credential ignores, MIT license template, pinned dependencies and hygiene tool |
| S1â€“S3 | Complete | Version-one configuration and CSV adapter, deterministic generator, as-of factor forecasts, risk model and costs |
| S4 | Complete | Long/short lot book, disposal policies and cash/tax ledger |
| S5â€“S6 | Complete | Single-period constrained QP, daily simulation, CLI, reports and invariants |
| S7â€“S11 | Complete | Tax-aware relaxation and sign fixing, wash-sale handling, investor types, calibration, liquidation, local UI and paired scenarios |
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
- The MIT copyright line is a placeholder for the repository owner's publication review.

## Review record

The known-answer tests cover random numbers, synthetic values, the closed-form portfolio solution, tax-aware lot swaps and short covers, lot ordering, holding terms, dividends and forward, partial, backward and short-side wash cases. Full backtests exercise the cash identity, feasibility residuals, determinism, benchmark replication, final liquidation, tracking-error calibration, the six-seed loss sanity experiment and four golden scenario summaries.

The direct OSQP comparisons passed all specified levels on the checked tiny and small synthetic runs using common inputs. Independent Clarabel paths and the larger timing experiments have documented differences. These are research simulations with the model assumptions stated in the documentation.

Before public release, review the tax-model assumptions, copyright placeholder, and chosen publication settings.

C++20 calendar operations use the standard chrono civil-date conversion. The seeded dates and closed-form tests verify the shared day convention.

## Local release verification (2026-12-20)

- Core commit: 3d10400
- Documentation commit: e93984a
- Full local doctest suite: 16 cases; both CTest labels passed; hygiene/comparison-tool unit tests and API smoke test passed.
- Fresh local clone: CMake configured and built the C++20 Release targets from pinned source dependencies. Fast CTest label, UI API smoke test and repository hygiene passed. The pinned third-party dependencies emit CMake compatibility warnings under the latest installed toolchain.
