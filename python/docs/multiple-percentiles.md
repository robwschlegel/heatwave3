# Several percentiles in one run

Heatwaves are usually detected against the 90th percentile and cold-spells
against the 10th. This page finds both (or uses any other set of percentiles)
while reading the data once. It needs heatwave3 1.6.4 or later.

The example uses the same test file as [Getting started](getting-started.md).

## 1. Run the analyses

Give {func}`~heatwave3.detect3` a list of percentiles, and a `coldSpells`
setting for each. The two lists are matched by position:

```python
import heatwave3 as hw3

sst_file = "inst/extdata/sst_test.nc"

out = hw3.detect3(sst_file,
                  name="demo",
                  climatologyPeriod=("1982-01-01", "2011-12-31"),
                  pctile=[90, 10],
                  coldSpells=[False, True],
                  daily="also")
```

All other arguments apply to every percentile.

```{important}
Set `coldSpells=True` for low percentiles. Without it, heatwave3 looks for
temperatures *above* the 10th percentile, which is most days.
```

This writes four files, whose paths are in `out`:

| File | `out` key | Content |
|---|---|---|
| `demo_clim.nc` | `clim` | climatology: `seas`, `thresh_p90`, `thresh_p10` |
| `demo_p90_events.nc` | `events_p90` | table of heatwaves |
| `demo_p10_events.nc` | `events_p10` | table of cold-spells |
| `demo_events_daily.nc` | `daily` | daily values of both (only with `daily`) |

## 2. Compare the events

```python
import pandas as pd

heatwaves = hw3.hw3_export(out["events_p90"])
coldspells = hw3.hw3_export(out["events_p10"])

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

## 3. Use the daily file

Most daily values are the same for heatwaves and cold-spells, so the file
holds them once:

| Variables | Stored |
|---|---|
| `temp`, `seas`, `intensity` | once |
| `thresh`, `event`, `event_no`, `category` | once for each percentile, e.g. `category_p90` and `category_p10` |

```python
daily = hw3.hw3_export(out["daily"],
                       vars=["intensity", "category_p90", "category_p10"],
                       time_range=("2010-01-01", "2010-12-31"))
```

With `slim=True` the file holds only `intensity` and the categories.

## With an existing climatology

{func}`~heatwave3.ts2clm3` and {func}`~heatwave3.detect_event3` take the same
lists, to compute the climatology once and detect events later:

```python
hw3.ts2clm3(sst_file, "demo", ("1982-01-01", "2011-12-31"), pctile=[90, 10])

hw3.detect_event3(sst_file, "demo", pctile=[90, 10], coldSpells=[False, True],
                  daily="also")
```

## How much does it save?

Heatwaves and cold-spells with their categories and daily values, on 26,596
pixels with 30 years of daily data and 8 threads:

| Method | Time | All files |
|---|---|---|
| Two `detect3()` calls, one for each percentile | 26 s | 2.7 GB |
| One `detect3()` call | 15 s | 1.5 GB |
| Two calls with `slim=True` | 20 s | 1.1 GB |
| One call with `slim=True` | 12 s | 0.6 GB |

The gain in time is larger when the files are slow to read, as on a network
disk.

## Good to know

- The results are identical to those of separate runs.
- A file with several thresholds needs `pctile` in `detect_event3()`,
  {func}`~heatwave3.detect_blob3` and {func}`~heatwave3.event_line3`; without
  it they stop and list the percentiles available. With a single threshold
  nothing changes.
- The events file records its percentile, so {func}`~heatwave3.category3` and
  {func}`~heatwave3.category_daily3` use the right threshold by themselves.
- To give each percentile its own files, pass a list of names, one for each,
  e.g. `name=["demo_mhw", "demo_mcs"]`.
- In R, use vectors instead of lists: `pctile = c(90, 10)` and
  `coldSpells = c(FALSE, TRUE)`.
