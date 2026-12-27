# Changelog

## heatwave3 1.6.5.9000

### Categories where the threshold is on the wrong side of the climatology

- **A day whose `thresh` is on the wrong side of `seas`, or equal to it,
  has no category**
  ([\#32](https://github.com/robwschlegel/heatwave3/issues/32)). Since
  1.4.0 almost all such days were category IV. They now count as gap
  days in the event percentages, and an event with only such days has
  category `NA`.
- **A day exactly on the 2x, 3x or 4x limit has the higher category in
  the daily output too**, as in the event percentages. A day exactly on
  the threshold no longer counts as moderate in the percentages.
- **[`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  reads from the event file whether its events are heatwaves or
  cold-spells**, instead of guessing it from the sign of the
  intensities, which could give wrong categories throughout a file. The
  new `coldSpells` argument is needed only for files that do not record
  it.
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md)
  reads it too: its `coldSpells` argument, `FALSE` before, no longer has
  to be set.
- [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md),
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md),
  [`detect_event_array3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event_array3.md)
  and
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md)
  have a `roundVal` argument, the decimals of the category limits
  (default 4, as before).
- These changes apply to R and Python. Regenerate affected daily files
  and event tables with stored categories. Event detection, dates and
  intensities are unchanged. The article [How event categories are
  defined](https://robwschlegel.github.io/heatwave3/articles/category-rules.html)
  gives the reasons and the differences from earlier versions and
  heatwaveR.

## heatwave3 1.6.5

### Daily and event categories on joined gap days

- A day between two joined heatwaves or cold spells keeps its event
  flag. Its daily category is zero unless the temperature strictly
  crosses the threshold. Previously a reversed ordering of the seasonal
  mean and threshold could assign Category IV to a gap day.
- Event percentages still include ties. A day now has to reach each
  lower level before it counts towards a higher one. This prevents
  negative percentages when the levels run in reverse.
- These changes apply to R and Python. Regenerate affected daily files
  and event tables with stored categories to pick up the correction.
  Event detection, dates and intensities are unchanged.

## heatwave3 1.6.4

### Heatwaves and cold-spells share their daily file

- **[`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  and
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  accept several `pctile` for one `name`**,
  e.g. `detect3(file, name = "sst", pctile = c(90, 10), coldSpells = c(FALSE, TRUE), daily = "also", ...)`.
  The percentiles share one climatology file and one per-day file. In
  the per-day file, temperature, seasonal climatology and intensity are
  computed and stored once, and the other variables once for each
  percentile (`category_p90`, `category_p10`, `event_p90`, etc.). Each
  percentile keeps its own event table (`sst_p90_events.nc`,
  `sst_p10_events.nc`). The results are identical to those of separate
  runs. Several `name`s still write separate files.
- **`intensity` in per-day files is stored as packed 32-bit integers**,
  like the event metrics since 1.6.0. Files are 20% (`slim = TRUE`: 40%)
  smaller, and heatwave3 reads the exact rounded value, where it was
  stored in single precision before. Other tools decode the
  `scale_factor`.
- [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  no longer reads back the climatology it has just written.

For heatwaves and cold-spells with `daily = "also"` on 26,596 pixels x
30 years of daily data, all files together take 1.5 GB instead of 3.4 GB
(0.6 instead of 1.7 GB with `slim = TRUE`), and
[`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
takes 14.5 s instead of 22 s (11.3 instead of 14.5 s), compared with
1.6.3.

## heatwave3 1.6.3

### Several analyses from one read of the data

- **One climatology file can hold several percentiles.**
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  with one `name` and several `pctile`, e.g.
  `ts2clm3(file, name = "sst", pctile = c(90, 10), ...)`, writes one
  `<name>_clim.nc` with a single `seas` and a threshold for each
  percentile (`thresh_p90`, `thresh_p10`). For two percentiles it is
  about 25% smaller than two files. Give one `name` for each percentile
  to write separate files, as in 1.6.2. Files with one percentile are
  unchanged.
- **[`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md),
  [`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md)
  and
  [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md)
  have a `pctile` argument**, which chooses the threshold from a file
  that holds several. They stop and list the percentiles available if it
  is not given.
- **[`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  runs several analyses from one read of the data.** `name`,
  `clim_file`, `pctile` and `coldSpells` may be vectors (lists in
  Python), e.g.
  `name = c("mhw", "mcs"), clim_file = "sst_clim.nc", pctile = c(90, 10), coldSpells = c(FALSE, TRUE)`.
  The results are identical to those of separate calls.
- **[`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  also takes several `name`s and `pctile`s, and now reads the data
  once** instead of twice (once for the climatology, once for
  detection), for one analysis too. For heatwaves and cold-spells with
  categories on 26,596 pixels x 30 years of daily data,
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  took 9 s, against 12 s for the same analyses in 1.6.2.
- The events file records the percentile of its threshold (`pctile`
  attribute), and
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  and
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md)
  use it to choose the threshold from a climatology that holds several.

## heatwave3 1.6.2

### Several percentiles in one call

- **[`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  computes several percentiles at once.** `pctile` and `name` may now be
  vectors (lists in Python) of the same length, e.g.
  `ts2clm3(file, name = c("sst_p90", "sst_p10"), pctile = c(90, 10), ...)`
  for heatwaves and cold-spells. Each percentile is written to its own
  `<name>_clim.nc`, identical to that of a separate call. The data are
  read, and the seasonal climatology computed, only once, so several
  percentiles take about as long as one.

## heatwave3 1.6.1

### Less memory, faster reading

- **Reading the input now takes about half the memory.** Temperatures
  are read straight into the order the computations need, where two full
  copies were held before, for one file and for lists or directories of
  files. The results are unchanged. On 26,596 pixels x 30 years of daily
  data, peak memory while reading fell from 2.2 to 1.1 times the size of
  the data, and reading took 1.6 to 3 times less time, depending on how
  the files are stored.

## heatwave3 1.6.0

### Smaller climatology and event files

- **The climatology and the event metrics are stored as packed 32-bit
  integers.** Each variable gets the `scale_factor` 10^-d of the fewest
  decimals d that hold all its values exactly (4 with the default
  `roundClm` and `roundRes`), and heatwave3 reads them back exactly, so
  every result is unchanged. On 6,649 pixels x 33 years of daily GLORYS
  data, the climatology is 5.9 MB instead of 24.1 MB and the event table
  13.3 MB instead of 40.2 MB, with the same run times. A variable that
  cannot be packed exactly (not rounded, or beyond the int32 range) is
  stored as double, as before. Files from earlier versions are read as
  before. Other tools (ncdf4, xarray, CDO) unpack the values by
  multiplying by `scale_factor`, which can differ from heatwave3’s
  values in the last bit; `round(x, 4)` restores them. See
  [`vignette("netcdf-output")`](https://robwschlegel.github.io/heatwave3/articles/netcdf-output.md).

### Bug fixes

- **Sea surface temperature stored as any integer type is now decoded.**
  `scale_factor`, `add_offset` and `_FillValue` were applied only to
  `short`, `byte` and `float` variables. Temperatures stored as `int`,
  `ushort`, `ubyte`, `uint` or 64-bit integers, or as packed `double`,
  were read without them, which gave wrong results without an error.
  Results for the storage types that were already decoded are unchanged.

### Changes

- **Climatology, event, per-day and proto-event files are read whatever
  their storage type.** Every function that reads them, in R and Python,
  now decodes packed variables (`scale_factor`, `add_offset`,
  `_FillValue`). A `scale_factor` of 10^-n is decoded by division, which
  returns values rounded to n decimals exactly. Files written by
  heatwave3 read as before.

## heatwave3 1.5.0

Zarr input and output (Python) and regional event detection from a
larger climatology.

- **Zarr input (Python only).** With `pip install 'heatwave3[zarr]'`,
  every function that reads sea surface temperature or a climatology
  ([`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md),
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md),
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md),
  [`exceedance3()`](https://robwschlegel.github.io/heatwave3/reference/exceedance3.md),
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md),
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md),
  [`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md),
  [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md))
  also accepts a Zarr store: a local path or a URL ending in `.zarr`
  (Zarr v2 or v3; `s3://` also needs `s3fs`). Only the region a call
  needs is read, into a temporary NetCDF next to the outputs that is
  removed afterwards, in the store’s own storage type and packing, so
  the results are those of a NetCDF holding the same data. Depth levels
  are counted from the surface down, so `depth = 0` is the surface level
  whatever the store’s convention (Copernicus Marine ARCO stores hold
  negative elevations, deepest first). A remote store that answers 403
  for a chunk it does not hold (e.g. all land) is read as missing data
  there; any other server error stops the run. Outputs record the store
  as `source_file`. A climatology may also be a Zarr store holding a
  heatwave3 climatology. Zarr input is the one feature R does not have:
  it will be added once an R Zarr library supports what heatwave3 needs.
- **Zarr output (Python only).**
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)
  writes any product (climatology, events, daily series, proto-events)
  to a Zarr v3 store when `file_out` ends in `.zarr`, local or at a URL
  (`s3://` needs `s3fs`).
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md),
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  and
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  gain a Python-only argument `zarr_out`, a directory or URL that
  receives a Zarr copy of every product they write, as
  `<name>_clim.zarr` and so on, next to the NetCDF files they still
  write and return. The store holds the product as stored in the NetCDF
  (variables, types, attributes and chunk shape), so it decodes to the
  same values, and is copied one block of chunks at a time, so memory
  use does not grow with the size of the product.
- **[`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  gains `lon_range`, `lat_range` and `time_range`** (R and Python, after
  `var_name`). `lon_range`/`lat_range` restrict detection to part of the
  climatology’s grid, so one climatology (e.g. global) can serve
  regional runs; the results equal those of a climatology made for the
  region alone. Without them, the climatology’s whole extent is used, as
  before. `time_range` limits detection to a period of the SST
  (single-file input only; a directory or list of files gives an error).
- **[`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  passes `time_range` on to the detection** (R and Python), so events
  are detected only in that period, as the climatology already was.
  Before, the period applied to the climatology only and events were
  detected over the whole series. With a directory or list of files,
  `time_range` now gives an error instead of being ignored.
- **A transposed climatology file is refused** (R and Python). The data
  of a climatology must be stored as `(lon, lat, doy)` or
  `(lon, lat, depth, doy)`; a file reordered by another tool was read
  without error and gave wrong values, and now stops with an error
  naming the order found.
- **Python 3.11 or later is required** (Python). Python 3.10 reaches its
  end of life in October 2026, and zarr 3, which Zarr input needs, does
  not support it. Wheels are built for Python 3.11 to 3.14.

## heatwave3 1.4.2

A choice of neighbourhood for
[`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md).
This version is released on PyPI but not on CRAN.

- **[`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md)
  gains `connectivity`** (R and Python, last argument), which sets the
  neighbours in the 3 x 3 x 3 lon/lat/time cube that join exceedance
  voxels into one blob: `6` (the default and the previous behaviour,
  faces only), `10` (adds the horizontal diagonals on the same day),
  `18` (adds all edges, including space-time diagonals) or `26` (all
  neighbours). The setting means the same with depth-resolved input: the
  cube applies on each depth level, and depth levels join only straight
  up and down at the same pixel and day, as before (8, 12, 20 or 28
  neighbours in all). The dateline wrap joins the same neighbours across
  the antimeridian. Higher settings only merge blobs. On the Bay of
  Biscay GLORYS12 series (1/12 degree, 1993-2025), 26 instead of 6 gave
  24% fewer blobs but only 3% fewer blobs of 5 days or more, and moved
  0.3% of exceedance voxels into another blob; the horizontal
  diagonals (10) accounted for most of the difference.
- **Documentation** of
  [`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md)
  now states exactly which neighbours connect (the “8-connectivity” of
  depth-resolved input meant faces only).
- **Clearer errors.**
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md) (R)
  reports “time_range must be dates” when no date in `time_range` can be
  read (base R’s “character string is not in a standard unambiguous
  format” came first), and
  [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md)
  (R and Python) reports “No data found at lon = …, lat = …” for a point
  outside the SST grid (the netCDF reader’s “No coordinates found within
  specified range” came first).

## heatwave3 1.4.1

Preparation for CRAN, coastlines in the Python maps, and a fix to the
climatology around the new year. This version is not released on PyPI;
the Python package stays at 1.4.0 there.

- **Climatology window at the new year (bug fix).** The 11-day window of
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  (and so of
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md))
  now takes the days before 1 January from the end of the previous year,
  and the days after 31 December from the start of the next year, as
  they follow each other in the time series. Previously, as in
  heatwaveR, the window wrapped around within each year, so that 1
  January was pooled with 27-31 December of the same year. The first and
  last years of the climatology period have no neighbouring year inside
  the period, and their windows across the new year are shorter. `seas`
  and `thresh` change within `windowHalfWidth` plus half of
  `smoothPercentileWidth` days of the new year (12 December to 20
  January with the defaults), and so do the events that overlap these
  days. heatwaveR 1.0.0 makes the same fix, so the results stay
  identical to heatwaveR’s.

- **Default thread count.** The default (half of the cores) is now at
  most 2 when `_R_CHECK_LIMIT_CORES_` is set (as by
  `R CMD check --as-cran`), and at most `OMP_THREAD_LIMIT` when that is
  set, as CRAN requires. An explicit `n_threads`,
  [`setHW3threads()`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md)
  or `R_HEATWAVE3_NUM_THREADS` is used as given.

- **[`plot_metric3()`](https://robwschlegel.github.io/heatwave3/reference/plot_metric3.md)
  (R)** draws the coastline only when `rnaturalearthdata` is installed
  as well as `rnaturalearth` and `sf`; without it, rnaturalearth tried
  to install it. `rnaturalearthdata` is now in Suggests.

- **[`plot_metric3()`](https://robwschlegel.github.io/heatwave3/reference/plot_metric3.md)
  (Python)** draws the coastline whenever `cartopy` is installed, and
  `cartopy` is now part of the `[plot]` extra. Only the part of the
  coastline inside the map is drawn, so saved vector files stay small.

- **Windows:** netCDF is linked from Rtools with `pkg-config`; nothing
  is downloaded when the package is installed.

- **Examples** of
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md),
  [`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md),
  [`exceedance3()`](https://robwschlegel.github.io/heatwave3/reference/exceedance3.md)
  and
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md)
  now run on the bundled data (`\donttest{}`).

- **Documentation:** a new article compares heatwave3 with heatwaveR,
  marineHeatWaves and xmhw on the Bay of Biscay GLORYS12 series
  (replacing the xmhw article, whose address now redirects to it), with
  a matching page in the Python documentation.

- **Maintainer:** Robert W. Schlegel. Albertus J. Smit remains an
  author.

## heatwave3 1.4.0

### Breaking changes: outputs now match heatwaveR exactly

heatwaveR is the reference for every heatwave3 output. On the bundled
`sst_test.nc` data (heatwaves and cold-spells), the climatology, all
event metrics, the event categories with `p_moderate` to `p_extreme`,
and the daily categories are now identical to
[`heatwaveR::ts2clm()`](https://robwschlegel.github.io/heatwaveR/reference/ts2clm.html),
[`detect_event()`](https://robwschlegel.github.io/heatwaveR/reference/detect_event.html)
and
[`category()`](https://robwschlegel.github.io/heatwaveR/reference/category.html).
Files written by earlier versions differ; regenerate them.

- **`p_moderate`, `p_strong`, `p_severe`, `p_extreme`** are now, as in
  [`heatwaveR::category()`](https://robwschlegel.github.io/heatwaveR/reference/category.html),
  the percentages of the event’s days at or beyond each category level
  (whole numbers, rounded half to even). The levels are
  `thresh + k * diff` (k = 0 to 3, `diff = thresh - seas`), each rounded
  to 4 decimals. The event’s category is the highest one with a non-zero
  percentage. Days below the threshold within a joined event are not
  counted, so the percentages can sum to less than 100. Previously they
  were fractions of the peak intensity.
- **[`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  gains `sst_file` (and `var_name`).** Computing categories for an event
  file without inline categories needs each event day’s temperature, so
  it now requires `clim_file` and `sst_file`.
- **Daily categories** (`detect_event3(daily = )`,
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md))
  use the same rounded levels with strict exceedance, as
  `heatwaveR::category(climatology = TRUE)`. In
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md),
  cold-spell event days with `thresh < ice_thresh` are category 5 (ice).
- **`rate_onset` and `rate_decline`** use heatwaveR’s formula: the peak
  anomaly minus the mean anomaly of the first event day and the day
  before it (last event day and the day after it for the decline),
  divided by the days to (from) the peak plus 0.5. They are `NA` when
  the event starts on the first day, or ends on the last day, of the
  series.
- **Cold-spell intensities and rates are negative**, as in heatwaveR
  (`detect_event3(coldSpells = TRUE)`,
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md),
  and `exceedance3(below = TRUE)`). The variances and the `_abs` metrics
  are unchanged.
- **Climatology:** 29 February in non-leap years is filled with the mean
  of 28 February and 1 March rounded to 2 decimals, and all rounding,
  means, sums and standard deviations follow R’s
  [`round()`](https://rdrr.io/r/base/Round.html),
  [`mean()`](https://rdrr.io/r/base/mean.html),
  [`sum()`](https://rdrr.io/r/base/sum.html) and
  [`sd()`](https://rdrr.io/r/stats/sd.html) (new `src/hw3_round.h`). The
  climatology is bit-identical to heatwaveR’s.
- **Known differences from heatwaveR**, both heatwaveR issues to be
  fixed there: the season is that of the event’s peak month (December to
  February = summer in the southern hemisphere), whereas
  [`heatwaveR::category()`](https://robwschlegel.github.io/heatwaveR/reference/category.html)
  uses calendar quarters; and heatwaveR joins up to `maxGap`
  non-exceeding days at the very end of the series into the last event,
  whereas heatwave3 ends the event on its last exceeding day.

### Changes

- **Python package on PyPI** (`pip install heatwave3`), with the same
  functions, arguments and outputs as the R package, built on the same
  C++ core. Its version is pinned to the R package’s (1.4.0 for both),
  so a version number means the same features in either language.
- **New
  [`detect_event_array3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event_array3.md)**
  (R and Python) detects events day by day in arrays instead of files,
  with the climatology already matched to each day (`seas` and `thresh`
  with the same dimensions as `temp`). It returns the per-day `event`,
  `event_no`, `intensity` and daily `category`, identical to the per-day
  file of `detect_event3(daily = "only")` for the same days and
  climatology, and no event metrics, which need whole events. Time is
  the first dimension in R and the last axis in Python, so neither
  copies its input; in Python it releases the GIL and runs under
  `xarray.apply_ufunc(dask = "parallelized")`. Because only the days in
  hand are compared, the full 366-day climatology is never loaded: on a
  17-day window of 99,735 pixels it takes 0.04 s on one thread, where
  writing the window to NetCDF and running
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  took 0.58 s on 8 threads and held the whole climatology in memory.
- **New `compression` argument** (0 to 9) in
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md),
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md),
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  and
  [`exceedance3()`](https://robwschlegel.github.io/heatwave3/reference/exceedance3.md)
  sets the zlib level of the NetCDF output. The default is now level 1
  (previously fixed at 4): files are about 3% larger and are written
  faster. `compression = 0` writes uncompressed files, several times
  larger but quickest to write.
- **Gridded outputs are compressed on all threads.** HDF5 compresses on
  one thread, which made writing the per-day products
  (`daily = "also"/"only"`, `protoEvent = TRUE`) the slowest step.
  heatwave3 now compresses the chunks of the climatology, daily and
  proto-event files on `n_threads` threads and stores them through HDF5;
  the files are byte-identical to before. Writing a daily file for 1,525
  pixels x 11,688 days takes 1.0 s with 4 threads (level 1), against 4.5
  s before (level 4, one thread). This needs HDF5 \>= 1.10.3 and zlib at
  build time, which `configure` finds next to libnetcdf; otherwise files
  are written on one thread as before (also on Windows).
- **New `slim` argument** in
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  and
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md):
  with `daily = "also"` or `"only"`, `slim = TRUE` writes only
  `intensity` and `category` to the per-day file (no `temp`, `seas`,
  `thresh`, `event` or `event_no`), and the dropped buffers are not
  allocated. On 5,569 pixels x 12,053 days the per-day file is 222 MB
  instead of 422 MB, and the run takes 2.7 s instead of 3.8 s on 8
  threads.
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)
  reads slim files.
- **Faster per-day output and event tables.** The per-day buffers are no
  longer zero-filled and then filled again on one thread before
  detection: each worker sets its own pixels. `seas`, `thresh` and
  `intensity` are held in float, as the files store them. Event tables
  are now also compressed on `n_threads` threads. On 5,569 pixels x
  12,053 days with 8 threads,
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  takes 1.6 s instead of 2.2 s for the event table and 3.8 s instead of
  5.1 s with `daily = "also"`. All outputs are unchanged.
- **[`library(heatwave3)`](https://robwschlegel.github.io/heatwave3/)
  loads in 0.1 s instead of 0.9 s.** ggplot2, scales and rlang moved
  from Imports to Suggests: they are loaded only when a plotting
  function
  ([`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md),
  [`plot_metric3()`](https://robwschlegel.github.io/heatwave3/reference/plot_metric3.md),
  [`geom_flame3()`](https://robwschlegel.github.io/heatwave3/reference/geom_flame3.md),
  [`geom_lolli3()`](https://robwschlegel.github.io/heatwave3/reference/geom_lolli3.md))
  is first used, and these functions ask for ggplot2 if it is not
  installed.

### Changes to defaults

- **`n_threads` defaults to `NULL`** in
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md),
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md),
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  and
  [`exceedance3()`](https://robwschlegel.github.io/heatwave3/reference/exceedance3.md),
  which uses the session default: half the available cores, unless
  changed with
  [`setHW3threads()`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md)
  or the `R_HEATWAVE3_NUM_THREADS` environment variable. Previously the
  default was one thread.

### Bug fixes

- **The climatology file’s `thresh` `long_name` contained stray bytes.**
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  wrote the attribute with a hard-coded length of 30 for the
  21-character text, so 9 bytes beyond the string were stored with it
  (read as `"threshold climatology\000var\000def "`, or
  `"threshold climatologyvardef "` in tools that drop the nulls; the
  exact bytes depend on the compiler). The `seas` and `var` long names
  carried a trailing null. All three lengths are now taken from the
  text. Values in the file were never affected.
- **Multi-threaded calls no longer wait out a progress interval.** With
  more than one thread, the main thread checked for completion every 80
  ms, so each climatology or detection step took at least 80 ms longer
  than its work. It is now woken as soon as the last pixel finishes; on
  the bundled test file `detect3(n_threads = 4)` drops from 0.19 s to
  0.04 s.
- **`event_line3(coldSpells = TRUE)`** picked the event with the largest
  intensity; it now picks the most intense cold-spell (the most
  negative).
- **The per-day product gave categories to days outside events.**
  `detect_event3(daily = "also")` (and `"only"`) assigned a Hobday et
  al. (2018) category (1 to 4) to every day above the threshold,
  including short exceedances that are not events (runs shorter than
  `minDuration`). The categories describe events, so these days are now
  `NA`, matching
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md).
  Categories on event days are unchanged. On the bundled `sst_test.nc`
  data, 4,217 non-event days (45% of the days that previously carried a
  category) lose their category. Category-day counts from daily products
  written by earlier versions are overstated; regenerate them.
- **`hw3_version()`** reported `"1.0.0"`; it now reports the package
  version.
- **[`geom_flame3()`](https://robwschlegel.github.io/heatwave3/reference/geom_flame3.md)
  crashed on series with missing values** when no point exceeded the
  threshold, or when `n_gap` bridging met a missing value (“missing
  value where TRUE/FALSE needed”). A missing value is now treated as not
  exceeding the threshold.
  [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md)
  was not affected (it drops incomplete days first).

### Changes

- **`quiet = TRUE` now silences all console output.** In
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md),
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  and
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  it previously suppressed only the post-computation summary, while the
  progress messages from the C++ core still printed. Warnings, such as
  files skipped with `skip_bad_files = TRUE`, are still shown.
- **[`exceedance3()`](https://robwschlegel.github.io/heatwave3/reference/exceedance3.md)
  gains `quiet`**, which suppresses its progress messages in the same
  way (warnings are still shown).
- **[`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md)
  is about 25 times faster.** The exceedance mask, the anomalies and the
  per-blob summaries are now vectorised instead of looping over every
  pixel and day in R; outputs are identical. On 42 years of daily OSTIA
  SST on a 31 x 21 grid it takes 2.3 s instead of 61 s. Voxel offsets
  are now computed in double precision, so they no longer overflow
  32-bit integers on grids with more than 2^31 voxels.

### Internal

- The C++ core no longer depends on Rcpp: the computation and
  orchestration code (`src/hw3_api.cpp`, `src/blob_core.cpp`) is shared
  with the Python package in development, and only the binding files use
  Rcpp. Outputs are unchanged.

## heatwave3 1.3.1 (2026-07-24)

### Bug fixes

- **[`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)
  crashed on event files containing `category = 0`.**
  `.event_df_from_indices()` mapped category codes to labels with
  `cat_labels[ev$category[idx]]`; indexing an R vector with `0` silently
  drops that element instead of returning `NA`, so a file with any
  degenerate zero-intensity events (e.g. ice-covered pixels where the
  seasonal threshold has collapsed to a single constant,
  `seas == thresh`) produced a shorter label vector than the data.frame
  it was assigned into, throwing `replacement has fewer rows than data`.
  Fixed by offsetting the lookup so out-of-range codes map to
  `NA_character_` instead of being dropped, which now holds row count
  regardless of what category codes appear in the file.

## heatwave3 1.3.0 (2026-07-16)

### New features

- **`depth_range`: native depth-resolved (4D) climatology and event
  detection.**
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  and
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  gain `depth_range = c(min_depth, max_depth)`, which keeps a contiguous
  band of depth levels as a real dimension instead of squeezing to a
  single level (the existing `depth` index argument is unchanged and
  still available).
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  needs no new argument – it reads the depth range straight off the
  climatology file it already loads, so climatology and event detection
  can never disagree about which levels they are comparing. Output
  NetCDF files write a real `depth` dimension/variable only when more
  than one level is present, so existing 3D output is byte-for-byte
  unchanged. Verified bit-exact against the legacy per-level-squeeze
  approach.
- **Per-day/proto-event output,
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md),
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md),
  [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md),
  and
  [`geom_flame3()`](https://robwschlegel.github.io/heatwave3/reference/geom_flame3.md)
  are all depth-aware.** The `daily`/`protoEvent` products gain a
  `depth` dimension when the source climatology is depth-resolved;
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)’s
  streaming subset reads gain a `depth_range` argument;
  [`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md)
  and
  [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md)
  auto-inherit the depth range from the climatology file the same way
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  does
  ([`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md)
  additionally gains an explicit `depth` argument, matched to the
  nearest level actually present in the climatology);
  [`geom_flame3()`](https://robwschlegel.github.io/heatwave3/reference/geom_flame3.md)’s
  `GeomFlame3` ggproto gains a `setup_data()` override that folds a
  mapped `depth` aesthetic into row grouping, so each depth level gets
  its own flame polygons instead of being drawn as one interleaved
  series.
- **[`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md)
  now connects blobs through the water column, not just across space and
  time.** Given a depth-resolved climatology, the union-find labeller
  connects voxels across four axes (longitude, latitude, depth, time)
  instead of three, by depth *index* (adjacent level) – not by a depth
  range or distance threshold. `event`/`daily` gain `depth_min_m`,
  `depth_max_m`, and `depthOfPeakIntensity_m`, plus the volumetric
  analogues of the existing area metrics: `totalVolume_km3`,
  `peakVolume_km3`, `meanVolume_km3` (volume = footprint area x vertical
  layer thickness, summed over the depth levels a blob occupies that
  day); `voxel` gains a `depth` column, and `rankBy` accepts the new
  volume metrics. The vestigial `connectivity` parameter (which only
  ever accepted `6`) is removed.
- **Two new vignettes.** *Depth-resolved (4D) marine heatwave analysis*
  walks through `depth_range` end to end – climatology, detection,
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md),
  and depth-resolved plotting with
  [`geom_flame3()`](https://robwschlegel.github.io/heatwave3/reference/geom_flame3.md)/[`geom_lolli3()`](https://robwschlegel.github.io/heatwave3/reference/geom_lolli3.md)/[`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md).
  *4D blob connectivity through the water column* demonstrates
  [`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md)’s
  depth connectivity, including a depth-time “Hovmoeller” view of a
  single blob’s vertical structure. Both compile against a small (2x2
  pixel, 5 depth-level) real GLORYS12 fixture bundled with the package
  (`inst/extdata/glorys_depth_test.nc`, plus a 32-file annual split for
  multi-file testing), so they actually run when the documentation site
  is built rather than needing a large external file.
- **New performance benchmark vignette**, *heatwave3 vs xmhw*, comparing
  `heatwave3` against the Python `xmhw` module on an OSTIA Mediterranean
  grid (104 lon x 60 lat, 6,240 ocean pixels, 15,706 daily steps,
  1982-2024). Measured on Ubuntu 24.04 (16 cores, R 4.6.0): `heatwave3`
  completes in 22.5 sec single-threaded (56x faster than the ca. 21 min
  `heatwaveR` serial baseline) and 7.4 sec on 12 threads (170x); `xmhw`
  without `dask` takes ca. 40 min.

### Bug fixes

- **[`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)’s
  climatology reader assumed `npixels = nlon*nlat`.** For a
  depth-resolved climatology file this silently misread the data (each
  pixel’s depth levels were interleaved into what the reader thought
  were separate horizontal pixels). Fixed alongside the `depth_range`
  work.
- **Stale
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)/[`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  examples were failing `R CMD check --as-cran`.** Several `@examples`
  blocks
  ([`block_average3()`](https://robwschlegel.github.io/heatwave3/reference/block_average3.md),
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md),
  [`plot_metric3()`](https://robwschlegel.github.io/heatwave3/reference/plot_metric3.md),
  [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md),
  [`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md))
  still called
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)/[`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  with the pre-1.2.0 positional-argument convention (separate
  `clim_file`/`event_file` paths). Under the current `name`-stem
  signature this let a tempfile path silently land in the `var_name`
  parameter slot, causing a `NetCDF: Variable not found` error – failing
  the `\donttest{}` examples in GitHub Actions CI without failing
  locally (`devtools::run_examples()` skips `\donttest{}` by default).
- **`category3(event_file, clim_file)` silently returned `NA` for every
  category instead of computing them.**
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  always writes a `category` NetCDF variable to the events file (filled
  with `0` when `category = FALSE` was passed), so `hw3_category()`’s
  C++ used mere presence of that field to decide whether categories were
  already computed – which was always true – and so never actually used
  `clim_file`, even when it was supplied precisely because the event
  file had none. Fixed by requiring at least one real (`1`-`4`) category
  code before treating them as pre-computed, matching the check
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  already used on the R side to raise its “clim_file is required” error.
  Found and fixed while raising test coverage (below).

### Testing

- **Test coverage raised from 77.6% to over 90%** (Codecov), via a
  five-step plan targeting the least-tested code: (1) tests for
  [`exceedance3()`](https://robwschlegel.github.io/heatwave3/reference/exceedance3.md),
  [`plot_metric3()`](https://robwschlegel.github.io/heatwave3/reference/plot_metric3.md),
  and
  [`block_average3()`](https://robwschlegel.github.io/heatwave3/reference/block_average3.md),
  which previously had none at all; (2) tests that force the multi-file/
  directory ingestion path (`hw3_detect_events_multi`,
  `hw3_category_daily_multi`, `hw3_read_sst_multi`) using the
  `glorys_depth_test_annual` fixture, previously untested for
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)/[`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md)/[`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md); (3)
  direct tests for `hw3_version()`, `hw3_pixel_clim()`,
  [`getHW3threads()`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md)/
  [`setHW3threads()`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md),
  and an explicit `n_threads > 1` run to exercise
  `hw3::parallel_for()`’s worker-pool branch (unreached by default on a
  2-core CI runner, regardless of what `n_threads` a test passed); (4)
  edge-case tests for `export.R` (RDS export, multi-chunk CSV writes,
  empty subset windows, malformed `time_range`, events-product
  `lon_range`/`depth_range` filtering, non-quiet console summaries),
  [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md)
  (directory input, event-centred window, error paths), and
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  (file-not-found, deprecated `S` argument). The
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  bug above was found in the course of this work.

### Documentation

- **Rebuilt pkgdown site** with the two new depth-resolved vignettes and
  the xmhw benchmark vignette indexed and linked from the navbar.
- **README** The Vignettes section now links each title to its pkgdown
  page; the Citation section gained DOIs for the Hobday et
  al. (2016, 2018) references; all external DOI/resource links (README
  and the pkgdown Resources menu) now open in a new tab; the
  installation section better distinguishes the `dev` branch from
  `main`.

### Internal

- **CI: macOS and Windows `R-CMD-check` jobs failed to find netCDF.**
  Neither runner ships libnetcdf, and `setup-r-dependencies`‘s automatic
  system-requirement resolution only covers Linux. Added a
  `brew install netcdf` step for macOS. For Windows, added
  `tools/winlibs.R` plus a rewritten `src/Makevars.win` that downloads a
  prebuilt netcdf-mingw bundle from `rwinlib/netcdf`, mirroring the CRAN
  `ncdf4` package’s approach – ultimately dropped from CI (below) after
  this still failed to link against Rtools’ UCRT toolchain (the bundled
  static libraries were built against the legacy MSVCRT runtime).
- **Windows removed from the CI test matrix.** `R-CMD-check` now runs
  macOS and Ubuntu only. Windows remains a best-effort build target via
  `src/Makevars.win` for anyone building locally, but is no longer
  covered by CI.

## heatwave3 1.2.0 (2026-06-04)

### Breaking changes

- **`name`-stem output replaces explicit output paths.**
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md),
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md),
  and
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  now take a single `name` argument (a path stem) and derive their
  output filenames from it:
  - [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
    writes `paste0(name, "_clim.nc")`.
  - [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
    writes `paste0(name, "_events.nc")`.
  - the per-day products use `"_events_daily.nc"` and
    `"_protoevents.nc"`. The old `file_out` / `file_out_clim` /
    `file_out_event` arguments are removed.
    [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)’s
    `clim_file` now defaults to `paste0(name, "_clim.nc")`.
- **`return_df` and `save_file` are removed.** The compute functions
  always write their native NetCDF and (invisibly) return the path(s)
  written. To read a product into R or export it to CSV/RDS/Parquet, use
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)
  (below).

### New features

- **Per-day output, controlled by paths/flags rather than extra return
  modes.**
  - `detect_event3(daily = "also")` writes a per-day companion NetCDF
    beside the event table; `daily = "only"` writes just the per-day
    file (no event table); `daily = "none"` (default) writes only the
    event table. The per-day product holds `temp`, `seas`, `thresh`,
    `intensity` (`temp - seas`), `event`, `event_no`, and the daily
    Hobday (2018) `category` (0 = none, 1 = I Moderate … 4 = IV
    Extreme).
  - `protoEvent = TRUE` writes the per-day proto-event series
    (`paste0(name, "_protoevents.nc")`) instead of the event table,
    mirroring `heatwaveR::detect_event(protoEvents = TRUE)`: `temp`,
    `seas`, `thresh`, `threshCriterion`, `durationCriterion`, `event`,
    `event_no`. Both are gridded `[lon, lat, time]` files with a
    `days since 1970-01-01` time axis. Verified against
    `heatwaveR::detect_event(protoEvents = TRUE)`: identical event
    counts and proto flags pixel-by-pixel.
- **[`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)
  is now a read/export hub for every product.** It auto-detects the
  product (climatology, events, daily, proto-events) via the C++ reader
  and either returns a long `data.frame` (whole, or the first `n` rows
  for a quick look) or writes a flat companion file
  (`.csv`/`.rds`/`.parquet`). It replaces the old
  `return_df`/`save_file` pathways.
- **[`category_daily3()`](https://robwschlegel.github.io/heatwave3/reference/category_daily3.md)**
  builds the per-pixel daily marine-heatwave (or cold-spell) category
  series for a date window straight from an SST file, a climatology, and
  an events file, entirely via the C++ readers. It reads only the
  requested SST time-window (a hyperslab) and re-runs no detection:
  event membership is read from the events file, so events that began
  before the window are still recognised (re-detecting on a short window
  would silently drop them). It returns the full daily grid with the
  same columns as the `detect_event3(daily = "also")` product
  (`lon, lat, t, temp, seas, thresh, intensity, event, event_no, category`),
  with `category` set on event-member exceedance days and `NA`
  elsewhere. This is a NetCDF-native replacement for the Marine Heatwave
  Tracker’s tidync-based `load_sub_cat_clim()` (about 240x faster per
  longitude in testing), with an `ice_thresh` argument for the
  cold-spell sea-ice category; the Tracker’s event-day subset is
  `subset(x, !is.na(category))`. `sst_file` may be a single multi-time
  file or a directory / vector of daily files (one time step each,
  e.g. daily-global OSTIA/GHRSST).

### Bug fixes

- **In-process multithreading no longer depends on OpenMP/`libomp`.**
  The parallel loops (climatology and event detection) now use C++
  `std::thread`. On macOS, a `dlopen`-ed `libomp` could fail to allocate
  its per-worker thread-local storage in a process carrying a large
  native footprint – terra / raster / sf with their GDAL stack, conda
  toolchains, or the Positron/`ark` kernel that embeds R – and segfault
  in `__kmp_suspend` the moment a multithreaded run started.
  `std::thread` uses pthreads and has no such dependency, so
  `n_threads > 1` is now reliable in any session and front-end. Results
  are unchanged (verified pixel-by-pixel). The package no longer detects
  or links an OpenMP runtime; `configure` reports
  `Parallelism: C++ std::thread`.
- **Noon-stamped daily products are no longer dated a day forward.** CF
  time parsing rounded each timestamp to the nearest day, so daily files
  stamped at 12:00:00 (OSTIA, GHRSST, MUR, and similar) were assigned to
  the *next* calendar day. Times are now mapped to the calendar day that
  contains them (floor), matching `heatwaveR`’s
  [`as.Date()`](https://rdrr.io/r/base/as.Date.html) truncation.
  Midnight-stamped data (for example OISST) is unaffected.
  Climatologies, events, and daily categories derived from noon-stamped
  inputs should be regenerated.
- **Streaming subset extraction in
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md).**
  `vars`, `lon_range`, `lat_range`, `time_range`, and `n` select a
  subset that is read straight from the NetCDF as a hyperslab: for the
  gridded products only the requested lon/lat/time window and the chosen
  variables are pulled from disk, so memory and I/O scale with the
  subset rather than the file. `time_range` takes dates for
  daily/proto-event products (and overlap-filters the events table);
  `lon_range`/`lat_range` filter the events table by per-event
  coordinate.

### Internal

- **`hw3_read_subset()`** (C++) performs the hyperslab read behind
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)’s
  subset path.
- **Post-computation console summary.**
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  and
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  print the head, tail, and summary statistics of each product written,
  with a pointer to
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md).
  Suppress with `quiet = TRUE`.
- **`hw3_read_daily_nc()`** and **`hw3_file_meta()`** read a per-day
  NetCDF and a product’s lightweight metadata (type, dimensions, row
  count) respectively.

## heatwave3 1.1.4 (2026-06-03)

### Documentation

- **Rebuilt pkgdown site** The public facing documentation website for
  heatwave3 was re-compiled. The new vignettes have been added, as well
  as links to other resources and a light/dark theme switch.

### Bug fixes

- **The package now builds on Linux with libstdc++.** The
  `#include <pthread.h>` in `src/hw3_omp.h` sat inside `namespace hw3`,
  so pthread’s symbols (`pthread_create`, `pthread_join`, and the rest)
  were declared as `hw3::pthread_*` rather than at global scope. When
  `hw3_omp.h` was the first translation unit to pull in `<pthread.h>`
  (for instance via `climatology.cpp` ahead of Rcpp), libstdc++’s
  threading shim `<gthr-default.h>` could not resolve `::pthread_create`
  and the build failed on Linux/g++. macOS/libc++ masked the fault by
  including `<pthread.h>` globally and early. The guarded `#include` now
  sits at global scope; the fork-handler functions remain inside the
  namespace.

### Internal

- **CI action versions updated.** `actions/upload-artifact@v3` is fully
  retired and hard-failed the `test-coverage` job; `actions/checkout@v3`
  was on the same deprecation path. Both are now pinned to `@v4` across
  the `R-CMD-check` and `test-coverage` workflows. The
  `r-lib/actions@v2` pins are unchanged, since `v2` is the current
  maintained major.

- **Generated `src/Makevars` is now git-ignored.** The `configure`
  script writes `src/Makevars` with machine-specific absolute paths at
  build time; only the `src/Makevars.in` and `src/Makevars.win`
  templates are tracked.

## heatwave3 1.1.3 (2026-06-02)

### New features

- **`ts2clm3(return_df = TRUE)`** now returns the computed climatology
  as a long data frame with `lon`, `lat`, `doy`, `seas`, and `thresh`,
  while still writing the primary NetCDF output.

- **Companion exports now use `save_file` only.**
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  and
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  now infer the requested companion export format from the extension of
  `save_file`. Supported extensions are `.csv`, `.rds`, and `.parquet`.
  If `save_file = NULL`, no companion file is written.

- **[`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  now implements gridded `threshClim2`.** Users may supply a secondary
  logical criterion as a NetCDF file, vector of files, or directory of
  daily files. Non-zero, non-missing values are treated as `TRUE`, and
  the secondary pass uses `minDuration2` and `maxGap2` with the same
  event logic as
  [`heatwaveR::detect_event()`](https://robwschlegel.github.io/heatwaveR/reference/detect_event.html).

- **CSV and Parquet companion exports are chunked.**
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)
  now streams CSV rows and writes Parquet row groups using a
  configurable `chunk_size`, reducing peak memory pressure for large
  gridded outputs.

### Bug fixes

- **OpenMP now works on macOS.** Multithreading had been silently
  disabled (the package ran single-threaded regardless of `n_threads`)
  by three faults in the `configure` OpenMP probe: the run-test checked
  the input vector instead of the
  [`.C()`](https://rdrr.io/r/base/Foreign.html) return value and so
  always “failed”; an undefined `SHLIB_CXX17FLAGS` spliced an `ERROR:`
  string into the compile flags; and the probe did not match the
  package’s own scheduling. The parallel loops now use
  `schedule(static, 1)` rather than `schedule(dynamic)` (same
  round-robin load balance, but needing only symbols present in every
  libomp; `schedule(dynamic)` requires `__kmpc_dispatch_deinit`, which
  R’s bundled libomp lacks, and that caused `dlopen` failures such as
  `symbol not found ... ___kmpc_dispatch_deinit`). On macOS the build
  now links R’s own libomp, so the whole R process shares a single
  OpenMP runtime instead of dragging in a second, conflicting copy. A
  new vignette, *Parallel performance*, documents OpenMP versus R-side
  (`parallel`) scaling and per-platform setup.

- **`detect_event3(return_df = TRUE)` now matches saved event CSV
  output.** The returned data frame now includes the full event-variable
  set written to the event NetCDF and companion CSV, including
  `pixel_index`, threshold-relative intensity metrics, and absolute
  intensity metrics. Category and season labels are returned as
  character values so that CSV reads and `return_df` output compare
  cleanly.

- **[`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  now passes through the current base-function options.** Companion
  output paths can be supplied separately for climatology and event
  outputs, and `detrend` is passed through to
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md).

- **[`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  now passes through secondary event-detection options.** `threshClim2`,
  `threshClim2_var_name`, `minDuration2`, and `maxGap2` are passed
  through to
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md).

- **NetCDF time calendars and temperature units are handled more
  defensibly.** Non-Gregorian CF calendars now fail with an explicit
  error instead of being silently interpreted as Gregorian, and
  climatology/event NetCDF outputs now preserve the input temperature
  units instead of hard-coding `degC`.

- **Multi-file input handling is fail-fast by default.** Unreadable
  files and mismatched grids now stop multi-file reads unless
  `skip_bad_files = TRUE` is supplied explicitly.

- **Event categories now use the unrounded peak intensity internally.**
  Category labels and progress values are still written with the
  requested rounding, but category boundaries are no longer affected by
  rounded `intensity_max` values.

- **[`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  is now documented and validated as a convenience wrapper.** Inline
  categories from `detect_event3(category = TRUE)` can be read without a
  climatology file; uncategorised event files now require `clim_file`
  with a clear error.

- **[`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md)
  now validates fragile arguments.** Unsupported connectivity, invalid
  return components, invalid ranking variables, singleton grids, and
  grid mismatches now fail with explicit errors.

## heatwave3 1.1.2 (2026-06-02)

### Bug fixes

- **[`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  no longer glues events across calendar gaps in the input SST stack.**
  When the input had missing days (e.g. unavailable OSTIA files), the
  run-length-encoding in `detect_pixel_events()` walked array indices
  rather than calendar dates. An event that had above-threshold days on
  both sides of a missing-data window was joined into one event whose
  reported `date_end − date_start + 1` was larger than `duration`
  (calendar-span \> index-count). The fix expands the per-pixel series
  to a dense daily array up front (mirroring what
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)
  has always done in `compute_pixel_clim`), filling missing dates with
  `NA`. `proto_event()` then breaks runs at the gap exactly as
  [`heatwaveR::detect_event()`](https://robwschlegel.github.io/heatwaveR/reference/detect_event.html)
  does via `make_whole()`. Verified by pixel-by-pixel agreement with
  heatwaveR (1705 / 1705 events on a Cape Town OSTIA region match
  exactly: same count, same date_start / peak / end, same duration,
  intensities to rounding precision) and by a synthetic 30-day-gap
  reproducer.

  Internal API change: `EventResult` gains three integer fields
  (`jd_start`, `jd_peak`, `jd_end`) holding the absolute Julian Day of
  the start, peak, and end of each event. `index_*` fields are now
  indices into the dense (gap-filled) array rather than the sparse
  input. Downstream code that uses `hw3_read_event_nc()` /
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  /
  [`block_average3()`](https://robwschlegel.github.io/heatwave3/reference/block_average3.md)
  is unaffected: the NetCDF event-file layout and the R-facing return
  values are unchanged.

## heatwave3 1.1.1 (2026-05-28)

### Bug fixes

- **[`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)**
  now validates that the parent directory of `file_out` exists before
  running the climatology computation. Previously, an invalid path
  (e.g. a typo such as `dev/test/clim.nc` when only `dev/tests/` exists)
  caused libnetcdf to fail at the *write* step with a misleading
  `Permission denied`, after the full per-pixel climatology had already
  been computed. The new check fires immediately with a clear
  `Output directory does not exist: ...` message.

- **[`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)**
  now correctly handles climatology files whose grid has a singleton
  longitude or latitude dimension. Previously
  [`ncdf4::ncvar_get()`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)
  dropped the singleton dimension by default, causing `seas[, j, i]` to
  fail with *incorrect number of dimensions*. The variable is now read
  with `collapse_degen = FALSE`.

- **[`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)**
  now writes Hobday et al. (2018) **category** and **season** values as
  human-readable labels (`"I Moderate"`, `"II Strong"`, …, `"Summer"`,
  `"Fall"`, …) when exporting an event file, matching the labels
  returned by
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md).
  Previously the raw integer codes (1–4) were written, making the
  exported CSV / RDA / Parquet hard to use directly.

## heatwave3 1.1.0 (2026-05-27)

### OpenMP thread management overhaul

Adopts data.table-style OpenMP patterns for safer, more portable
parallelism.

#### New features

- **[`getHW3threads()`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md)
  /
  [`setHW3threads()`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md)**
  — package-level thread management. Defaults to 50% of available cores
  (polite). Overridable via the `R_HEATWAVE3_NUM_THREADS` environment
  variable. The per-function `n_threads` parameter still takes
  precedence when set.

- **Auto-detect OpenMP on macOS** — the `configure` script now performs
  a compile-link-run test (following data.table’s approach) that probes
  five OpenMP variants in order: user flags, `-fopenmp`, Apple Clang
  `-Xclang -fopenmp -lomp`, Homebrew libomp (ARM64 and Intel). Each test
  compiles a small program with `schedule(dynamic)` and runs a parallel
  reduction in R, catching runtime symbol conflicts that compile-only
  tests miss. Falls back to single-threaded gracefully.

- **Fork safety** — a `pthread_atfork` handler (registered at package
  load via `.onLoad`) drops to 1 thread before fork and restores
  afterward, preventing deadlocks when heatwave3 is used inside
  [`parallel::mclapply()`](https://rdrr.io/r/parallel/mclapply.html).

#### Internal improvements

- **Never calls `omp_set_num_threads()`** — all parallel regions now use
  `#pragma omp parallel for num_threads(nt)` with a private thread
  count, eliminating the global side effect that changed thread counts
  for other OpenMP-using packages in the R session.

- **`src/hw3_omp.h` compatibility header** — provides stub macros
  (`omp_get_thread_num()`, `omp_get_max_threads()`, etc.) when `_OPENMP`
  is not defined, eliminating `#ifdef _OPENMP` guards from source files.

- **Thread throttling** — at least 100 iterations per thread to avoid
  OpenMP overhead on small grids.

------------------------------------------------------------------------

## heatwave3 1.0.0 (2026-05-27)

### Major: C++ reimplementation

This release is a ground-up rewrite of heatwave3. All core algorithms
(climatology, event detection, categorisation, block averages) are now
implemented in C++17 with OpenMP parallelism and direct libnetcdf I/O.
The previous R/heatwaveR-based implementation is fully replaced.

#### New features

- **Inline category computation** — `detect_event3(category = TRUE)`
  computes Hobday et al. (2018) severity categories (I Moderate through
  IV Extreme) during event detection, writing them directly to the event
  NetCDF. This eliminates the separate
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  call and the second read of the climatology file.

- **Cold-spell categories** — category computation now uses
  `|seas - thresh|` as the category width, correctly handling both
  heatwaves (thresh \> seas) and cold-spells (thresh \< seas).
  Previously,
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  returned all NAs for cold-spell events.

- **`hemisphere` parameter** — replaces the cryptic `S = TRUE` boolean
  with `hemisphere = "south"` (or `"north"`). Used for season naming in
  category output. Backward-compatible: the `S` parameter is still
  accepted in
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md).

- **`return_df` parameter** — `detect_event3(return_df = TRUE)` returns
  the event table as a tidy `data.frame` directly, avoiding the
  write-then-read round-trip for interactive use.

- **Progress reporting** — climatology and event detection now emit
  progress updates (percentage complete) from the C++ OpenMP loops,
  visible in the R console during long-running jobs.

- **`hw3_read_metric_summary()`** — new C++ function that reads a single
  metric from the event NetCDF and aggregates per pixel in C++, for
  efficient spatial plotting without reading the full event table into
  R.

- **[`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  as primary entry point** — now accepts `category`, `hemisphere`, and
  `return_df` parameters, making it the single function needed for a
  complete analysis pipeline.

#### Eliminated ncdf4 dependency

- All four R functions that previously used the ncdf4 package
  (`category3`, `block_average3`, `plot_metric3`, `event_line3`) now use
  the package’s own C++ NetCDF reader. This eliminates a class of
  segfaults caused by symbol collisions when ncdf4 and heatwave3 both
  linked against libnetcdf in the same R session.

#### Performance

- [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  and
  [`block_average3()`](https://robwschlegel.github.io/heatwave3/reference/block_average3.md)
  are now pure C++. On a 5.6M-event Benguela dataset,
  [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md)
  completes in ~3 seconds (previously ~15 minutes in R with ncdf4).
- [`plot_metric3()`](https://robwschlegel.github.io/heatwave3/reference/plot_metric3.md)
  aggregation is now C++-backed via `hw3_read_metric_summary()`.

#### Other improvements

- Event NetCDF files now contain `category`, `p_moderate`–`p_extreme`,
  `season`, and `hemisphere` variables when produced with
  `category = TRUE`.
- `read_event_netcdf()` gracefully handles older event files that lack
  category fields.
- Cleaned up ggplot2 code in
  [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md)
  and
  [`plot_metric3()`](https://robwschlegel.github.io/heatwave3/reference/plot_metric3.md):
  proper [`expression()`](https://rdrr.io/r/base/expression.html) axis
  labels, composable plot objects, no hard-coded colours.

#### Breaking changes

- `category3(S = TRUE)` is deprecated in favour of
  `category3(hemisphere = "south")`. The `S` parameter is still accepted
  but will be removed in a future release.
- Event NetCDF files produced with `category = TRUE` contain additional
  variables. This does not break reading by older code, which simply
  ignores unknown variables.

------------------------------------------------------------------------

## heatwave3 0.0.4 (2024-06-13)

- [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  catches NA pixels before calculating climatologies

## heatwave3 0.0.3 (2024-01-22)

- [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  now converts hourly data to daily before running detection code
- It also checks for pixels with missing data and handles them
  accordingly

## heatwave3 0.0.2 (2023-12-29)

- Small tweak to get codecov to 100%

## heatwave3 0.0.2 (2023-12-05)

- Pushing codecov up towards 100%
- Changed **`heatwaveR`** dependence to development version

## heatwave3 0.0.1 (2023-08-31)

- Connecting to codecov

## heatwave3 0.0.1 (2023-08-28)

- Updating examples and adding tests

## heatwave3 0.0.1 (2023-08-27)

- Package now checks and builds correctly
- Added example dataset as CSV for now

## heatwave3 0.0.0.9006 (2023-08-20)

- Added if gates at the start of
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  to catch common errors

## heatwave3 0.0.0.9005 (2023-08-17)

- Added option to output the results as .csv

## heatwave3 0.0.0.9004 (2023-07-30)

- [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  now returns the full event metric output.

## heatwave3 0.0.0.9003 (2023-07-29)

- Initial CRAN submission.
