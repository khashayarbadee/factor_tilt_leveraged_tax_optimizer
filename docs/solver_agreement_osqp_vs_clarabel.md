# How closely OSQP and Clarabel agree

This engine solves every optimization with OSQP, a C library. The Python sister project offers OSQP (the same problem, built the same way) and Clarabel (through CVXPY). This note answers one question: do the two solvers give the same numbers? Checked on 2026-12-23 with Python 3.13, OSQP 1.1.3 and Clarabel 0.11.1, on the real monthly data (read locally, not stored here) and on Python-made synthetic data.

**Short answer.** For one optimization, yes, to the precision asked for: at the default tolerance (`solver.eps` 1e-8) the weights agree to about $10^{-6}$ or better, and at 1e-10 to about $10^{-9}$. A whole backtest is a different matter: the two-step trade choice turns a difference of $10^{-9}$ into a different trade for a few stocks, and from then on the paths separate. This happens between two Clarabel tolerances too, so it is a property of the two-step method, not a fault of either solver. Tighter OSQP settings do not stop it.

## One month, one optimization

The first step of a rebalance is a single convex problem with one best answer. Saved from Python's OSQP run on the real data (130/30, four-factor signal), solved again by each solver. Weight gaps are the largest gap on any stock, against Clarabel at 1e-12.

| Month | Solver and tolerance | Largest weight gap | Notes |
|---|---|---|---|
| 1995-04-03 (501 stocks) | Clarabel 1e-8 | $2.4\times10^{-8}$ | |
| | OSQP 1e-8 (the default) | $1.4\times10^{-6}$ | objective equal to 5 digits |
| | OSQP 1e-10 | $8.5\times10^{-10}$ | |
| | OSQP 1e-12 | $1.3\times10^{-10}$ | objective equal to 9 digits |
| 2005-01-03 (521 stocks) | Clarabel 1e-8 | $3.3\times10^{-7}$ | |
| | OSQP 1e-8 | $7.3\times10^{-9}$ | |
| | OSQP 1e-10 | $1.0\times10^{-9}$ | 14,325 iterations, 4 seconds |
| | OSQP 1e-12 | none | stopped at 2 million iterations (9 minutes) |

So tighter OSQP settings do close the gap for a single optimization, down to about $10^{-9}$. Below 1e-10 OSQP may not finish, which is why the settings stop `solver.eps` at 1e-10 (in both projects).

## Why whole backtests still separate

After the first step, the engine decides for each stock with a loss lot whether it may only be sold or only be bought in the second step (a wash-sale rule: a stock cannot be sold at a loss and bought in the same month). The rule, the same in both projects, is "sell side if the first step sold more of its lots than it bought, buy side otherwise" (`guess` in `src/optimizer.cpp`). For a stock the first step neither sold nor bought, both amounts are zero up to solver rounding, so the side is decided by which rounding error is larger.

| Month | Stocks with a loss lot | Decided by a gap under $10^{-6}$ | Sides different from Clarabel 1e-10 |
|---|---|---|---|
| 1995-04-03 | 24 | 6 (4 neither sold nor bought) | OSQP 1e-8: 1 stock; OSQP 1e-10: 2 stocks; Clarabel 1e-8: none |
| 2005-01-03 | 29 | 10 (all neither sold nor bought) | Clarabel 1e-8: 6 stocks; OSQP 1e-8 and 1e-10: none |

A different side gives a different second-step problem. In 1995-04, OSQP at 1e-10 and 1e-12 ends the month with weights up to 3.2% away from Clarabel's (22 stocks over 0.01%), while OSQP at 1e-8 differs on one stock whose best trade is zero on either side, and agrees to $2\times10^{-6}$. In 2005-01 it is Clarabel at 1e-8 that differs from Clarabel at 1e-10, by 0.2%. A tighter tolerance makes the rounding errors smaller, not zero, so it does not decide these ties the same way.

## Whole runs

The same 30-month run (60 stocks, 130/30 with the tilt on, seed-7 Python data) with each solver. Largest weight gap against Clarabel at 1e-10:

| Run | Rebalances 1, 2, 3, 4 | Worst over 30 | Pre-tax CAGR |
|---|---|---|---|
| Clarabel 1e-10 (reference) | 0, 0, 0, 0 | 0 | 14.30% |
| Clarabel 1e-8 | 5e-6, 8e-5, 8e-5, 8e-5 | 8e-5 | 14.30% |
| Python OSQP 1e-8 | 2e-6, 6e-6, 3e-2, 7e-2 | 7e-2 | 15.11% |
| C++ OSQP 1e-8 | 2e-6, 6e-6, 3e-2, 7e-2 | 7e-2 | 16.71% |
| Python OSQP 1e-10 | 7e-8, 6e-6, 1e-2, 1e-3 | 5e-2 | 14.64% |
| C++ OSQP 1e-10 | 7e-8, 6e-6, 1e-2, 4e-2 | 7e-2 | 15.09% |

C++ and Python on OSQP at the same tolerance give the same weights (to $10^{-11}$) for the first three rebalances and then separate the same way, because their rounding errors differ in the last digits.

A scratch test (not in either engine) treated a gap under $10^{-6}$ as "neither", which then always means the buy side. OSQP then stayed within $6\times10^{-6}$ of Clarabel for eight rebalances instead of two, and separated at the ninth, where OSQP's second step failed its check and fell back to the first step's answer. With that rule Clarabel's own CAGR on this run moved from 14.30% to 15.90%: the tie rule changes results as much as the choice of solver. It was not adopted. A later test on real monthly data, over several hundred runs of the Python project, found that single runs move but averages over many start dates hardly do, so both projects keep the simple rule.

## Months OSQP does not settle at its usual pace

OSQP adjusts its step size (rho) as it goes. Both projects let it do so every 25 iterations, a fixed count so that a run gives the same numbers on any machine. At that pace about one optimization in 400 never settles: the step size keeps moving, and OSQP stops at its limit of 200,000 iterations with the dual residual stuck near $3\times10^{-4}$ (it needs $10^{-8}$). A million iterations do not help. Clarabel solves these problems without trouble.

This mattered. When a solve failed, the engine kept the holdings for a month, used the first step's trades, or lifted the turnover limit although a portfolio within it existed. On 31 years of real data (130/30, four-factor signal) that happened 24 times in 372 months in an earlier version of this project, and 24 times with Python's OSQP option.

A slower pace solves them. These are the 15 problems out of 6,577 that this engine could not solve on a set of ten-year real-data runs, solved again from a fresh start with Python's build of OSQP and a limit of 50,000 iterations:

| Step size adjusted every | Solved of 15 |
|---|---:|
| 25 iterations | 9 |
| 500 iterations | 15 (14 of them within 25,000 iterations) |

At 100 or 200 iterations three or four stay unsolved. Where both paces solve a problem the weights agree to $4\times10^{-7}$. So since 2026-12-24 this project stops a solve after 25,000 iterations at the usual pace, starts it again with a step size adjusted every 500 iterations, and then, if needed, every 1,000 (`src/osqp_solver.cpp`). Every other solve is untouched. The 31-year run now has no unsolved month, no fallback and no lifted turnover limit, as with Clarabel. Python's OSQP option still has only the first pace.

## What this means

- The results of one study should come from one engine and one solver, with the others used as checks; differences between runs of the size shown above are differences between equally valid solver paths.
- For the same month and the same starting portfolio, this project gives the answer of the Python project's default solver, Clarabel, for every setting ([the check](cross_check.md#month-by-month-from-the-same-portfolio)). That includes the hard tracking-error limit, which Clarabel takes as a quadratic constraint and this project solves with a price on risk ([how](model.md#4-calibration-and-tracking-error)), and the pinned signal exposure.
- Left to themselves over many tax-aware months, no two solvers stay on the same path digit for digit, not even Python's own two.
