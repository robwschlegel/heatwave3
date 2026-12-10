# Several percentiles in one run

Heatwaves are usually detected against the 90th percentile and cold-spells
against the 10th. {func}`~heatwave3.ts2clm3` computes both thresholds (or any
others) in one run: give `pctile` a list, and `name` a list of output names,
one for each percentile.

The data are read, and the seasonal climatology computed, only once, so two
percentiles take about as long as one. On 26,596 pixels with 30 years of daily
data and 8 threads, one run for both took 6.8 s and two separate runs 13.2 s.
This needs heatwave3 1.6.2 or later.

The example uses the same test file as [Getting started](getting-started.md).

## 1. Compute the climatologies

```python
import heatwave3 as hw3

sst_file = "inst/extdata/sst_test.nc"

hw3.ts2clm3(sst_file,
            name=["demo_p90", "demo_p10"],
            climatologyPeriod=("1982-01-01", "2011-12-31"),
            pctile=[90, 10])
```

The names and percentiles are matched by position, so this writes two files:

| File | Percentile | Used to detect |
|---|---|---|
| `demo_p90_clim.nc` | 90th | heatwaves |
| `demo_p10_clim.nc` | 10th | cold-spells |

Each file is identical to the one a separate run would write. The seasonal
climatology (`seas`) is the same in both, and only the threshold (`thresh`)
differs.

## 2. Detect the events

Detection still takes one percentile at a time. With the same names as in
step 1, {func}`~heatwave3.detect_event3` finds each climatology by itself:

```python
mhw = hw3.detect_event3(sst_file, "demo_p90")
mcs = hw3.detect_event3(sst_file, "demo_p10", coldSpells=True)
```

```{important}
Set `coldSpells=True` for low percentiles. Without it, `detect_event3()`
looks for temperatures *above* the 10th percentile, which is most days.
```

## 3. Compare the results

```python
import pandas as pd

heatwaves = hw3.hw3_export(mhw["events"])
coldspells = hw3.hw3_export(mcs["events"])

pd.DataFrame({
    "events": [len(heatwaves), len(coldspells)],
    "mean duration (days)": [heatwaves["duration"].mean(),
                             coldspells["duration"].mean()],
    "mean intensity (°C)": [heatwaves["intensity_mean"].mean(),
                            coldspells["intensity_mean"].mean()],
}, index=["heatwaves", "cold-spells"]).round(2)
```

```{literalinclude} _generated/percentiles.txt
:language: text
```

## More than two percentiles

The lists can be any length. For example, to compare increasingly strict
heatwave thresholds:

```python
pctiles = [90, 95, 99]
names = [f"demo_p{p}" for p in pctiles]

hw3.ts2clm3(sst_file, names, ("1982-01-01", "2011-12-31"),
            pctile=pctiles)
for name in names:
    hw3.detect_event3(sst_file, name)
```

## Good to know

- `name` and `pctile` must have the same length, and each name must be
  different; otherwise `ts2clm3()` stops before reading any data.
- All other arguments (region, baseline period, smoothing and so on) apply to
  every percentile.
- {func}`~heatwave3.detect3` takes only one name and one percentile. For
  several, use `ts2clm3()` then `detect_event3()`, as above.
- In R, use vectors instead of lists: `name = c("demo_p90", "demo_p10")` and
  `pctile = c(90, 10)`.
