# Several percentiles in one run

Heatwaves are usually detected against the 90th percentile and cold-spells
against the 10th. This page finds both (or uses any other set of percentiles)
while reading the data as few times as possible. It needs heatwave3 1.6.3 or
later.

The example uses the same test file as [Getting started](getting-started.md).

## 1. Compute the climatology

Give {func}`~heatwave3.ts2clm3` a list of percentiles:

```python
import heatwave3 as hw3

sst_file = "inst/extdata/sst_test.nc"

hw3.ts2clm3(sst_file,
            name="demo",
            climatologyPeriod=("1982-01-01", "2011-12-31"),
            pctile=[90, 10])
```

This writes one file, `demo_clim.nc`, with a threshold for each percentile:

| Variable | Content | Used to detect |
|---|---|---|
| `seas` | seasonal climatology | both |
| `thresh_p90` | 90th percentile | heatwaves |
| `thresh_p10` | 10th percentile | cold-spells |

## 2. Detect the events

Give {func}`~heatwave3.detect_event3` a list of names, with a percentile and a
`coldSpells` setting for each. The lists are matched by position:

```python
mhw, mcs = hw3.detect_event3(sst_file,
                             name=["demo_mhw", "demo_mcs"],
                             clim_file="demo_clim.nc",
                             pctile=[90, 10],
                             coldSpells=[False, True])
```

This writes `demo_mhw_events.nc` and `demo_mcs_events.nc`. All other arguments
apply to every analysis.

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

## Everything in one call

{func}`~heatwave3.detect3` does steps 1 and 2 from a single read:

```python
mhw, mcs = hw3.detect3(sst_file,
                       name=["demo_mhw", "demo_mcs"],
                       climatologyPeriod=("1982-01-01", "2011-12-31"),
                       pctile=[90, 10],
                       coldSpells=[False, True])
```

The events are the same. The climatology goes to one file for each name
(`demo_mhw_clim.nc` and `demo_mcs_clim.nc`) instead of one shared file.

## How much faster is it?

On 26,596 pixels with 30 years of daily data and 8 threads, heatwaves and
cold-spells with their categories took:

| Method | Reads of the data | Time |
|---|---|---|
| Two climatologies, then two detections | 3 | 12 s |
| Steps 1 and 2 above | 2 | 10 s |
| `detect3()` | 1 | 9 s |

The gain is larger when the files are slow to read, as on a network disk. The
shared climatology file was 35 MB, against 47 MB for two files.

## Good to know

- The results are identical to those of separate runs.
- A file with several thresholds needs `pctile` in `detect_event3()`,
  {func}`~heatwave3.detect_blob3` and {func}`~heatwave3.event_line3`; without
  it they stop and list the percentiles available. With a single threshold
  nothing changes.
- The events file records its percentile, so {func}`~heatwave3.category3` and
  {func}`~heatwave3.category_daily3` use the right threshold by themselves.
- To give each percentile its own climatology file, pass `ts2clm3()` a list of
  names, one for each.
- In R, use vectors instead of lists: `pctile = c(90, 10)` and
  `coldSpells = c(FALSE, TRUE)`.
