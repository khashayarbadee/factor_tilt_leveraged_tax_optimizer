# Mathematical model

The engine simulates a taxable investor who repeatedly reallocates a long/short equity portfolio using factor forecasts, an annual factor risk model and the investor's actual tax lots. The optimization takes place in pre-trade NAV units.

## 1. Portfolio and forecasts

Let $V_t$ denote cash plus signed market value immediately before trading. For asset $i$, $w_{0,i}$ is its current signed portfolio weight, and $w_i$ is its target signed weight. Long weights are positive and short weights are negative. The benchmark is a fixed-share, capitalization-weighted universe,

$$
w_{b,i}(t)=\frac{N_iP_i(t)}{\sum_jN_jP_j(t)}.
$$

The input file supplies dated factor scores. At date $t$, use the most recent complete signal panel dated at or before $t$. Every factor is clipped to the configured winsorization threshold and standardized cross-sectionally. Normalize the selected factor weights and standardize the composite score $z_i$ once more. The annual active return forecast is

$$
\alpha_i=m\cdot IC\cdot \sqrt{D_i}\,z_i
$$

where $D_i$ is specific variance, $IC$ is the assumed information coefficient, and $m$ is the tilt multiplier. A zero factor-weight sum results in zero forecast.

The linear risk model has exposure matrix $X$, diagonal annual factor covariance $\Sigma$, and diagonal specific variance $D$. The market factor occupies the first column; remaining columns represent sectors.

$$
\Omega=X\Sigma X^\mathsf{T}+\mathrm{diag}(D),
\qquad
TE(w)=\sqrt{(w-w_b)^\mathsf{T}\Omega(w-w_b)}.
$$

The auxiliary variable $y=X^\mathsf{T}(w-w_b)$ retains a diagonal QP Hessian.

## 2. Single-period optimization

![Rebalance optimization flow](figures/optimization-flow.svg)

[Editable Excalidraw diagram](figures/optimization-flow.excalidraw)

Write $\Delta$ for the years of forecast return, risk and borrow cost weighed against one-time trading cost and tax: $\text{rebalance trading days}/252$ (one month in twelve in the monthly engine), or `risk.horizon_years` when it is set. Write $\gamma$ for risk aversion, and $\gamma_{\rm tax}$ for the tax aversion coefficient.

For every asset, let $g_i\geq0$ denote gross trading, $w_i$ signed target weight. For an already held asset, define its side $\sigma_i\in\{-1,+1\}$, add quantity $a_i\geq0$, and sale or cover of lot $j$, $0\le s_{ij}\le v_{ij}$, where $v_{ij}$ is the lot's current market value divided by $V_t$. For a flat asset, $p_i,m_i\geq0$ open a long or short position. The implementation uses zero bounds on inapplicable variables.

$$
\begin{aligned}
y-X^\mathsf{T}w&=-X^\mathsf{T}w_b\\
w_i-\sigma_i a_i+\sigma_i\sum_j s_{ij}-p_i+m_i&=w_{0,i}\\
g_i-a_i-\sum_j s_{ij}-p_i-m_i&=0.
\end{aligned}
$$

If $l_i,c_i$ are nonnegative long and short book weights, minimize

$$
\begin{aligned}
F={}&-\Delta\alpha^\mathsf{T}(w-w_b)\\
&+\frac{\Delta\gamma}{2}\left(y^\mathsf{T}\Sigma y
+\sum_i D_i(w_i-w_{b,i})^2\right)\\
&+\Delta\sum_i f_i c_i
+\sum_i\left(\kappa_i g_i+\frac{1}{2}q_i g_i^2\right)\\
&+\gamma_{\rm tax}\sum_{i,j}T_{ij}s_{ij}
+\epsilon\sum_i(l_i+c_i).
\end{aligned}
$$

The fixed $\epsilon=10^{-6}$ penalty resolves long/short indeterminacy. The solver tolerance is a separate setting.

| Limit | Mathematical form |
|---|---|
| Long and short books | $\sum l_i\le L,\ \sum c_i\le S$ (see Book sizes) |
| Net exposure | $n_{\min}\le \sum w_i\le n_{\max}$ |
| Beta | $\lvert X_{\mathrm{market}}^\mathsf{T}(w-w_b)\rvert\le \beta_{\mathrm{tol}}$ |
| Sector active weights | $\lvert\sum_{i\in s}(w_i-w_{b,i})\rvert\le b_{\mathrm{sector}}$ |
| Position bounds | $U_i^L=\max(u_L,1.5w_{b,i},w_{0,i})$, $U_i^S=\max(u_S,-w_{0,i})$ |
| One-way turnover | $\frac12\sum_i g_i\le \tau$, except initial cash deployment |
| ADV participation | $g_i\le \eta ADV_i/V_t$ |

**Beta band and industry limit.** `exposure.beta_tol` (default 0.05) keeps the portfolio's beta within 0.05 of the benchmark's own beta on the date, so 0.95 to 1.05 when the benchmark beta is 1.00. `exposure.sector_active_max` (default 0.05) keeps each industry within 5% of portfolio value of its benchmark weight, up or down. Both are hard limits in every solve. In the monthly engine of both projects, and in the daily engine of the C++ project, `summary.json` reports `limits_check` (the allowed values, the largest gaps seen and the number of rebalances outside each limit, more than $10^{-5}$ past it) and `limits_check.csv` gives the values at each rebalance.

### Book sizes

`exposure.book_rule` decides what `long_max` $=L$ and `short_max` $=S$ mean.

- `required` (default): a 130/30 setting holds 130% long and 30% short. The upper limits stay hard. The lower limits $\sum l_i\ge L-u_L$ and $\sum c_i\ge S-u_S$ use shortfalls $u_L,u_S\ge0$ that cost 10 per unit of NAV, far above any trading cost, tax or risk trade-off. The books are met whenever the other limits allow it. Otherwise the rebalance still solves, gets as close as it can and logs a warning (`counts.book_short` in the summary). A configuration with $L-S$ outside the net exposure limits is rejected.
- `ceiling`: $L$ and $S$ are upper limits only. The optimizer may use less, often with no short book at all.

Held positions keep their side during an individual rebalance, with closure followed by possible reopening on a later date. Under the required rule a flat asset may also open on one side only, so the two books cannot be filled with offsetting positions in the same asset. New shorts go to the lowest forecasts: the short book's share of gross exposure, $S/(L+S)$ of the names, widened or narrowed when per-asset limits make room scarce. When the holdings leave no room for a book, as in an appreciated long-only start, the lowest-forecast holdings carry a penalty of 5 per unit of weight so that they are sold, and they can be opened on the other side at a later rebalance. This side rule is a heuristic, not an exact mixed-integer solution.

When the other limits can only be met by trading more than the turnover limit, a rebalance that would otherwise fail is solved again without the turnover limit for that rebalance only, and the warning says so (the monthly engine counts them in `counts.turnover_limit_lifted`).

A financing spread adds $\Delta\,f_{\mathrm{fin}}\,z$ to the objective using $z\ge0$ and $z\ge\sum_i w_i-1$.

### Sparse QP representation

The common variable order is $[w,g,y,a,p,m,s,z]$, with the last block used for the optional financing spread. The diagonal Hessian uses:

- $P_{ww}=\Delta\gamma D$
- $P_{gg}=q$
- $P_{yy}=\Delta\gamma\Sigma$

The linear coefficient of a closed lot is $\gamma_{\rm tax}T_{ij}$. The constant

$$
C=\Delta\alpha^\mathsf{T}w_b+\tfrac12\Delta\gamma\sum_iD_iw_{b,i}^2
$$

is restored when reporting the objective. The native C++ implementation builds compressed sparse column matrices. The Python OSQP backend builds the same columns, rows and identity bounds. Its reference Clarabel backend uses CVXPY to express the equivalent convex problem.

### Trading and financing costs

$$
\kappa_i=\frac{\max(\text{spread multiplier}\times H_i+\text{commission bps},\ \text{lowest cost bps})}{10^4},
\qquad q_i=b\,\sigma_{d,i}\frac{V_t}{ADV_i}.
$$

Here $H_i$ is the half-spread in basis points, $b$ the impact coefficient, and $\sigma_{d,i}$ the daily total volatility implied by the factor risk model. For an executed signed dollar trade $u_i V_t$, subtract

$$
\kappa_i|u_i V_t|+\tfrac12 q_i(u_iV_t)^2/V_t
$$

from cash. The lowest cost is `costs.min_cost_bps`, zero by default. Borrow fees accrue on yesterday's short values, and cash interest accrues daily at annual rate divided by 252. Negative cash also pays the financing spread.

## 3. Capital tax

Each open lot carries a share magnitude, side, basis per share, actual trade date, acquisition date (which can be tacked), and remaining replacement capacity. Gains per dollar closed are

$$
r_{ij}^{\rm gain}=\begin{cases}(P_i-b_{ij})/P_i & \text{long}\\
 (b_{ij}-P_i)/P_i & \text{short}.\end{cases}
$$

The lot coefficient $T_{ij}=r_{ij}^{\rm gain}\times r_{\rm tax}$ can be negative. A long lot becomes long-term after more than 365 calendar days in this model. Short covers use the short-term rate. A full-offset investor can use losses immediately at their corresponding rate. The long-term-only investor first nets short-term gains against short-term losses within each calendar year at the short-term rate, and only a net short-term loss is valued at the long-term rate. The ledger books the change in that year's tax at each sale, so the order of sales within a year does not matter. A wash sale that later disallows a loss reverses it in the year of the sale that realized it. The optimizer uses the marginal rate implied by the year-to-date net; it does not model one rebalance taking that net through zero.

The least-tax-first-out (LTFO) policy disposes of lots with the lowest dollar tax rate first. The tax-aware QP assumes this policy. Highest-basis-first (HIFO, reversed for shorts) and FIFO are available with tax-agnostic optimization. Auto uses LTFO for positive tax aversion and HIFO for zero tax aversion.

### Example — lot selection

At a sale price of \$100, an investor owns three lots of 100 shares each.

| Lot | Basis | Holding period | Tax per dollar closed |
|---|---:|---:|---:|
| L1 | \$130 | 400 days | -0.0714 |
| L2 | \$90 | 500 days | +0.0238 |
| L3 | \$120 | 100 days | -0.0816 |

Closing 150 shares LTFO disposes of L3 first and 50 shares of L1. At short- and long-term rates of 40.8% and 23.8%, the capital tax flow is
$-2{,}000(0.408)-1{,}500(0.238)=-1{,}173$ dollars, a credit to the separate tax account. The HIFO and FIFO flows are $-1{,}122$ and $-119$ dollars. The tests check all three against these hand-calculated amounts.

### Wash sales

![Wash-sale example](figures/wash-sale-example.svg)

[Editable Excalidraw diagram](figures/wash-sale-example.excalidraw)

The model uses a same-asset, same-side calendar-day replacement window. A loss sale matches shares of eligible recent purchases; shares remaining unmatched produce a loss record. A later replacement purchase within the window can reverse the original credit, adjust basis and tack the prior holding period. The model tracks replacement capacity so each share is matched only once.

Before processing a multi-lot disposal, the ledger determines the entire set of quantities to close in lot-policy order. The remaining positions are then eligible for backwards replacement matching. This keeps the allocation stable, excludes shares sold in the same order from replacement, and avoids cascading lot splits during execution.

The optimizer uses conservative flags. An unmatched prior loss can block adding on its side. A recent lot with positive replacement capacity suppresses negative tax coefficients for that asset for the current period. The exact ledger performs share-by-share matching, including partial replacements and the short-side basis adjustment.

### Two-stage relaxation

Loss credits make the objective of signed net trades piecewise and potentially nonconvex. The relaxed QP permits additions and reductions of the same asset. Stage 1 gives an objective lower bound. For assets with negative lot tax coefficients, choose the dominant direction from total closed quantity versus additions. Stage 2 fixes that direction, resolves the QP and records its objective. The second objective should satisfy $F_2\ge F_1-10^{-7}\max(1,\lvert F_1\rvert)$; the margin covers solver rounding.

A failed second solve triggers a retry with signs fixed only when the relaxed net quantity exceeds $10^{-4}$ in absolute NAV weight. The stage-1 solution may be used as a logged fallback. A failed stage-1 solve holds current weights. When tax aversion is zero, compact mode aggregates the position into one pseudo-lot and solves once. The daily tax ledger remains active.

Execute only net trades $u_i=w_i-w_{0,i}$. A target position worth less than \$1 (or a millionth of NAV) counts as zero and is sold out in full, leaving no residual shares. Other trades below \$1 are ignored. Reductions are processed before additions.

## 4. Calibration and tracking error

`tilt.mode = scale` uses the selected multiplier directly. In the daily engine `te_target` solves a cost-free flat first-date QP and bisects the multiplier until ex-ante tracking error is within $10^{-4}$ of the annual target. Unreachable targets return the nearest tested endpoint with a warning.

The monthly engine resets the multiplier every 12 months with its own search ([monthly engine](monthly_engine.md)).

Two settings act on the risk of the portfolio that is really held:

- `risk.te_max` is a soft cap. It retries the rebalance with risk aversion multiplied by 1.5, up to six times. The engine logs the risk coefficient used and warns if the cap is still exceeded.
- `risk.te_limit`, or `tilt.limit_te_at_target`, is a hard limit inside the solve,

$$
y^\mathsf{T}\Sigma y+\sum_iD_i(w_i-w_{b,i})^2\le\overline{TE}^2+o,\qquad o\ge0,
$$

where the excess $o$ has a large cost, so the limit gives way, by as little as possible, only when no portfolio inside it meets the other limits. This is a quadratic constraint. The Python project gives it to its default solver, Clarabel, as it is. OSQP takes no quadratic constraints, so this project uses a price instead: it adds $\lambda\,TE^2$ to the objective, which is the same as a higher risk aversion, and searches the $\lambda$ between 0 and the cost of the excess at which the tracking error is exactly the limit. That portfolio is the answer to the original problem, too: $\lambda=0$ when the limit does not bind, and the full cost of the excess when no portfolio can meet it.

## 5. Daily accounting and outcomes

![Data flow](figures/data-flow.svg)

[Editable Excalidraw diagram](figures/data-flow.excalidraw)

At each date after the first, accrue interest and borrow cost on the prior balances; process long dividends, short payments in lieu and their configured taxes; update the total-return benchmark. Rebalance at the configured trading-day interval using today's close. Trade costs reduce portfolio NAV; capital and dividend taxes reduce the separate tax account, while credits increase it. The tax balance earns the cash rate.

$$
V_t=\text{cash}_t+\sum_i P_i(t)\,q_i(t),\qquad
V_t^{\mathrm{after}}=V_t+\text{tax account}_t.
$$

The benchmark reinvests dividends, tracks a corresponding dividend tax account and optionally realizes a final long-term capital gain. Initial appreciated holdings use basis $P/(1+\text{embedded gain})$. Optional liquidation closes all holdings at the final date and reports both pre- and post-liquidation performance.

CAGR uses $(T-1)/252$ years and the initial NAV as denominator. Realized tracking error is the sample standard deviation of daily portfolio-minus-benchmark returns multiplied by $\sqrt{252}$. Tax alpha is the difference between after-tax and pre-tax excess CAGR:

$$
\mathrm{TaxAlpha}=(CAGR_{P,a}-CAGR_{B,a})-(CAGR_{P,p}-CAGR_{B,p}).
$$

The net capital loss ratio is recognized cumulative capital losses less realized gains divided by initial NAV. Wash reversals decrease the relevant loss counter.

## 6. Closed-form verification

The first reference test uses three equal-weight assets, no costs, a fully flat start and only a binding net-exposure equality. Let $A=X\Sigma X^\mathsf{T}+\mathrm{diag}(D)$. The first-order condition is

$$
w=w_b+\frac1\gamma A^{-1}(\alpha-\lambda\mathbf1),
\qquad
\lambda=\frac{\mathbf1^\mathsf{T}A^{-1}\alpha}{\mathbf1^\mathsf{T}A^{-1}\mathbf1}.
$$

With the example parameter values in the reference tests, the analytically calculated weights are 0.35772358, 0.34796748 and 0.29430894. The objective is -0.000052845531, including the benchmark constant. Both solver families and the native C++ solver are tested against these values.

## 7. Research scope

Both engines assume fractional shares and federal-style capital and dividend taxes, at the configured flat rates or a local year schedule. Losses are used at once, except by the `limited_gains` investor, who carries unused losses forward.

The daily engine also assumes a fixed list of stocks, a complete common trading calendar, fixed share counts for benchmark weights, and a static diagonal factor covariance and specific risk. The [monthly engine](monthly_engine.md) handles changing index members, mergers, spin-offs, delistings and a dated risk model.

State-level tax detail, multi-period forecasting and live execution are not modeled.

The wash-sale treatment is an explicit research approximation at the security and account level. Actual tax treatment depends on applicable rules, account structure and transaction details.

This is a simulation for research. It is not tax or investment advice.
