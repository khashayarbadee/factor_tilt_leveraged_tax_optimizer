# Benchmarks

These timings were measured with version 0.1.0, when 130/30 was a ceiling. They have not been re-run for later changes.

## Protocol

Seed 42, first 504 trading dates (24 scheduled monthly rebalances). Appreciated benchmark start with 50% embedded gain, 130/30 exposure ceilings, wash-sale rules on. Tax aversion 0 in agnostic mode and 1 in aware mode. Each row records the fastest of three complete runs. Data generation or loading is timed separately; total time includes the backtest, risk inputs, optimization, accounting and report-construction overhead. Solver milliseconds include formulation and solve time. The recorded timings are a local measurement and can vary with system workload.

Hardware: Intel Core i9-14900K (24 cores, 32 logical processors), 63.7 GiB RAM, Windows 11 Pro. C++ used MSVC Release with native OSQP 1.0.0; Python used Python 3.13, OSQP 1.1.3 or CVXPY 1.9.4/Clarabel 0.11.1.

## Same CSV input and direct OSQP

The following matched-input experiments load the identical CSV data folder in both languages. The ratio is reported for rows that meet the 0.10 percentage-point CAGR targets.

<!-- BENCH START -->
| Preset | Mode | Assets | Python s | C++ s | Python / C++ | Python median ms | C++ median ms | CAGR agreement | Holds (Py/C++) |
|---|---|---:|---:|---:|---:|---:|---:|---|---|
| small | agnostic | 50 | 0.947 | 0.758 | 1.25x | 28.26 | 25.98 | Pass | 0/0 |
| small | aware | 50 | 0.807 | 0.551 | 1.47x | 19.35 | 14.67 | Pass | 0/0 |
| medium | agnostic | 200 | 3.619 | 3.055 | 1.18x | 124.09 | 109.91 | Pass | 0/0 |
| medium | aware | 200 | 9.033 | 9.282 | — | 192.43 | 230.27 | Miss | 0/0 |
| large | agnostic | 500 | 9.807 | 8.453 | — | 347.13 | 319.49 | Miss | 0/0 |
| large | aware | 500 | 69.659 | 64.277 | — | 441.16 | 449.50 | Miss | 3/3 |
<!-- BENCH END -->

The 50-asset modes and the 200-asset agnostic mode meet the outcome tolerance. The 200-asset aware and both 500-asset modes missed at least one target. At 500 assets in aware mode, each engine recorded three failed-hold rebalances. The long solve times and path sensitivity are visible in the raw local benchmark CSVs. Interpret the timing rows with missed outcome targets as diagnostic observations.

## Independent reference solver timing

These experiments use the deterministic generator independently in each language, with Python's CVXPY/Clarabel reference and C++ OSQP. They measure algorithm and modeling choices in addition to language overhead. Outcome equivalence is assessed separately in the cross-implementation report.

| Preset | Mode | Python Clarabel total s | Python median solve ms | C++ native total s |
|---|---|---:|---:|---:|
| small | agnostic | 0.715 | 24.00 | 0.729 |
| small | aware | 1.365 | 50.69 | 0.591 |
| medium | agnostic | 1.384 | 43.71 | 3.109 |
| medium | aware | 2.791 | 105.45 | 11.420 |
| large | agnostic | 2.815 | 87.26 | 9.026 |
| large | aware | 6.298 | 239.80 | 65.990 |

On this system the Clarabel reference often completes the larger QPs faster than OSQP. Native OSQP performance for the matched small and medium-agnostic runs is modestly faster than the Python sparse-matrix path. Large, tightly solved tax-aware OSQP problems are a separate performance target for further research.

## Run the protocol

Python:

```powershell
.\.venv\Scripts\python.exe -m talsopt bench --preset small --backend osqp --data data/synth_small --out bench/results_py.csv
```

C++:

```powershell
.\build\Release\talsopt.exe bench --preset small --data data/synth_small --out bench/results_cpp.csv
```

Use one common data folder for a matched experiment. The `--data` option takes a single preset; omit it to generate the deterministic preset in memory. The default repetition count is three.

```powershell
python tools/bench_report.py path_to_python_timing_csv path_to_cpp_timing_csv
```

The command suppresses ratio claims whenever either CAGR measure exceeds the comparison tolerance.
