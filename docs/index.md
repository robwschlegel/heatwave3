# heatwave3

**`heatwave3`** detects marine heatwaves (MHWs) and cold-spells (MCS)
directly on gridded NetCDF files and Zarr stores using the Hobday et
al. (2016, 2018) definition. It is a ground-up C++ reimplementation of
[**`heatwaveR`**](https://robwschlegel.github.io/heatwaveR/), designed
for gridded datasets rather than individual time series.

**One package, two languages.** `heatwave3` is both an R package and a
Python package, built on the same C++ core. Both expose the same
functions, with the same arguments, defaults and outputs, and their
versions are pinned together so that every release has the same features
in R and Python. Results are identical between the two languages, and
the Python test suite checks every output against R’s. The one
difference is Zarr: Python reads and writes Zarr stores (local or
remote) today, and R will gain this once an R Zarr library supports what
heatwave3 needs. See [R and Python](#r-and-python) for installation.

\
`remotes``::`[`install_github`](https://remotes.r-lib.org/reference/install_github.html)`(``"robwschlegel/heatwave3"``)``   ``# R`

``` bash
pip install heatwave3                                 # Python
```

## Why heatwave3?

Working with large gridded ocean temperature datasets (such as OISST,
OSTIA, GLORYS, CMIP6) using **`heatwaveR`** requires looping over each
pixel individually in R. For a 400 × 200 grid with 40 years of daily
data, this takes over an hour. **`heatwave3`** addresses this with:

1.  **C++17 implementation** of all core algorithms (climatology, event
    detection, categorisation, block averages)
2.  **`std::thread` parallelism** across pixels, since each pixel is
    independent
3.  **Direct NetCDF I/O** via libnetcdf, with no R or Python NetCDF
    packages needed at runtime, plus **Zarr input and output** in Python
    (via xarray and zarr-python)

### Performance

Benchmarked on the OSTIA South-West Indian Ocean reanalysis (400 × 200
grid, ca. 50,000 ocean pixels, 14,276 daily time steps), Apple M5 Max:

| Method                 | Time       | Speedup |
|------------------------|------------|---------|
| heatwaveR (serial)     | ca. 69 min | 1×      |
| heatwave3 (1 thread)   | 4.3 min    | **16×** |
| heatwave3 (12 threads) | 1.9 min    | **36×** |

For larger grids using daily files (Benguela region, 260 × 360 pixels,
16,049 daily OSTIA files, 12 threads): **3.4 minutes** end-to-end.

## Features

- **Climatology** (`ts2clm3`). Sliding-window percentile with Type-7
  quantile, circular-padded rolling mean smoothing, and optional linear
  detrending (Jacox et al. 2020).
- **Event detection** (`detect_event3`). Threshold exceedance,
  run-length encoding, gap joining, and 19 event metrics. MCS support.
  Optional inline Hobday et al. (2018) categories.
- **All-in-one pipeline** (`detect3`). Climatology, detection, and
  optional categories in a single call from one `name` stem; read
  results back with
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md).
- **Spatial blob detection** (`detect_blob3`). 4D connected-component
  labelling with voxel-level footprint output.
- **Event categorisation** (`category3`). Hobday et al. (2018)
  Moderate/Strong/Severe/Extreme categories, for both MHW and MCS.
- **Yearly aggregation** (`block_average3`) and **static threshold
  exceedance** (`exceedance3`).
- **Plotting**. `event_line3`, `geom_flame3`, `geom_lolli3`, and
  `plot_metric3` (C++-backed spatial aggregation).
- **Flexible input**. Single multi-timestep NetCDF file, directory of
  daily files, or explicit file vector; in Python also a local or remote
  Zarr store (HTTPS or S3, Zarr v2 and v3).
- **Automatic dimension detection**. Identifies
  lon/lat/time/depth/temperature from CF attributes, standard names, and
  units (works with GHRSST, OISST, OSTIA, ERA5, CMIP6, NEMO, GLORYS).
- **Progress reporting**. Percentage-complete updates during long
  climatology and detection runs.
- **NetCDF-native output, exported on demand**. The compute functions
  always write gridded NetCDF;
  [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)
  reads any product back into R or Python or converts it to CSV, RDS
  (R), Parquet, or Zarr (Python), with optional variable and
  lon/lat/time/depth subsetting. In Python, `zarr_out` on
  [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md),
  [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
  and
  [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
  also writes a Zarr copy of each product.
- **Numerical equivalence**. Climatology and event metrics match
  **`heatwaveR`** to rounding precision, validated pixel-by-pixel.

## R and Python

The Python package has the same functions, arguments and outputs as the
R package, built on the same C++ core, and is on PyPI. Its version is
pinned to the R package’s, so both have the same features, with one
exception: Python also reads and writes Zarr stores (local or remote),
which R will gain once an R Zarr library supports what heatwave3 needs.
The rest of this README uses R; every example has a direct Python
equivalent.

``` bash
pip install heatwave3            # NetCDF only
pip install "heatwave3[zarr]"    # adds Zarr input and output
```

``` python
import heatwave3 as hw3
out = hw3.detect3("sst.nc", "run1", ("1982-01-01", "2011-12-31"), category=True)
events = hw3.hw3_export(out["events"])   # a pandas DataFrame
hw3.hw3_export(out["clim"], file_out="run1_clim.zarr")   # NetCDF product to Zarr
```

Documentation: <https://heatwave3.readthedocs.io>. The source is in
[`python/`](https://github.com/robwschlegel/heatwave3/tree/main/python).

### System requirements

heatwave3 requires the **netCDF C library** (version 4.0+). The
`configure` script finds it automatically via `nc-config` or
`pkg-config`.

**macOS:**

``` bash
brew install netcdf
```

**Ubuntu / Debian:**

``` bash
sudo apt install libnetcdf-dev
```

**Fedora / RHEL:**

``` bash
sudo dnf install netcdf-devel
```

### In-process parallelism

**`heatwave3`** uses C++ `std::thread` for in-process parallelism, not
OpenMP. There is no OpenMP toolchain to install or enable – no `libomp`,
no `omp.h`, nothing for `configure` to probe for – since `std::thread`
is part of the C++ standard library and works out of the box on every
platform. Earlier versions used OpenMP; it was replaced because a
`dlopen`-ed `libomp` could crash on macOS when heatwave3 ran alongside
other native-heavy packages (terra, sf, GDAL) or inside IDEs that embed
R (e.g. Positron). See the [Parallel
performance](https://robwschlegel.github.io/heatwave3/articles/parallelism.html)
vignette for the full story and a performance comparison.

### Thread management

**`heatwave3`** defaults to **50% of available cores** (overridable via
`R_HEATWAVE3_NUM_THREADS`). Control threads at the session level or per
function call:

\
[`library`](https://rdrr.io/r/base/library.html)`(`[`heatwave3`](https://robwschlegel.github.io/heatwave3/)`)`\
[`getHW3threads`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md)`(``)``       ``# check current default`\
[`setHW3threads`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md)`(``8``)``      ``# use 8 threads for all subsequent calls`\
[`setHW3threads`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md)`(``0``)``      ``# reset to default (50% of cores)`\
\
`# Or override per call:`\
[`detect_event3`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)`(``...``, n_threads ``=`` ``12``)`

**`heatwave3`** has no OpenMP dependency, so it can never change thread
counts for other OpenMP-using packages in the same session. It is also
fork-safe under
[`parallel::mclapply()`](https://rdrr.io/r/parallel/mclapply.html): each
parallel region joins its worker threads before returning, so no
heatwave3 threads are ever alive at fork time.

## Quick start

\
[`library`](https://rdrr.io/r/base/library.html)`(`[`heatwave3`](https://robwschlegel.github.io/heatwave3/)`)`\
\
`sst_file`` ``<-`` ``"path/to/sst.nc"``  ``# or a directory of daily files`\
\
`# All-in-one: climatology + event detection + categories. A single 'name' stem`\
`# writes benguela_clim.nc and benguela_events.nc.`\
[`detect3`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)`(`\
`  file_in           ``=`` ``sst_file``,`\
`  name              ``=`` ``"benguela"``,`\
`  climatologyPeriod ``=`` `[`c`](https://rdrr.io/r/base/c.html)`(``"1991-01-01"``, ``"2020-12-31"``)``,`\
`  lon_range         ``=`` `[`c`](https://rdrr.io/r/base/c.html)`(``15``, ``35``)``,`\
`  lat_range         ``=`` `[`c`](https://rdrr.io/r/base/c.html)`(``-``38``, ``-``28``)``,`\
`  category          ``=`` ``TRUE``,`\
`  hemisphere        ``=`` ``"south"``,`\
`  n_threads         ``=`` ``4`\
`)`\
\
`# Read the events back as a data.frame (or a quick preview with n =)`\
`events`` ``<-`` `[`hw3_export`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)`(``"benguela_events.nc"``)`\
[`head`](https://rdrr.io/r/utils/head.html)`(``events``)`\
[`table`](https://rdrr.io/r/base/table.html)`(``events``$``category``)`

### Cold-spell detection

\
`# Use pctile = 10 for the cold tail`\
[`detect3`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)`(`\
`  file_in           ``=`` ``sst_file``,`\
`  name              ``=`` ``"benguela_cold"``,`\
`  climatologyPeriod ``=`` `[`c`](https://rdrr.io/r/base/c.html)`(``"1991-01-01"``, ``"2020-12-31"``)``,`\
`  pctile            ``=`` ``10``,`\
`  coldSpells        ``=`` ``TRUE``,`\
`  category          ``=`` ``TRUE``,`\
`  hemisphere        ``=`` ``"south"``,`\
`  n_threads         ``=`` ``12`\
`)`\
\
[`table`](https://rdrr.io/r/base/table.html)`(`[`hw3_export`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)`(``"benguela_cold_events.nc"``)``$``category``)`

### Per-pixel time series plot

\
[`event_line3`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md)`(``sst_file``, ``"benguela_clim.nc"``, lon ``=`` ``25.0``, lat ``=`` ``-``34.0``,`\
`            start_date ``=`` ``"2018-01-01"``, end_date ``=`` ``"2019-12-31"``)`

### Spatial map of peak intensity

\
`# C++-backed per-pixel aggregation, efficient even for millions of events`\
[`plot_metric3`](https://robwschlegel.github.io/heatwave3/reference/plot_metric3.md)`(``"benguela_events.nc"``, metric ``=`` ``"intensity_max"``, summary ``=`` ``"mean"``)`

### Event categories (standalone)

\
`# Reads pre-computed categories from event file (no clim_file needed)`\
`cats`` ``<-`` `[`category3`](https://robwschlegel.github.io/heatwave3/reference/category3.md)`(``"benguela_events.nc"``)`\
[`table`](https://rdrr.io/r/base/table.html)`(``cats``$``category``)`\
\
`# Or compute them for event files written without categories (needs the SST)`\
`cats`` ``<-`` `[`category3`](https://robwschlegel.github.io/heatwave3/reference/category3.md)`(``"benguela_events.nc"``, ``"benguela_clim.nc"``, sst_file ``=`` ``sst_file``,`\
`                  hemisphere ``=`` ``"south"``)`

### Using daily files

\
`# Pass a directory. All .nc/.nc4 files are read, sorted, and merged`\
[`ts2clm3`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)`(`\
`  file_in ``=`` ``"/path/to/daily_ostia/"``,`\
`  name ``=`` ``"ostia"``,`\
`  climatologyPeriod ``=`` `[`c`](https://rdrr.io/r/base/c.html)`(``"1991-01-01"``, ``"2020-12-31"``)``,`\
`  n_threads ``=`` ``12`\
`)`

### Spatial blob detection

\
`blobs`` ``<-`` `[`detect_blob3`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md)`(`\
`  sst_file  ``=`` ``sst_file``,`\
`  clim_file ``=`` ``"benguela_clim.nc"``,`\
`  minVoxels ``=`` ``200``,`\
`  topN      ``=`` ``6``,`\
`  return    ``=`` `[`c`](https://rdrr.io/r/base/c.html)`(``"event"``, ``"daily"``, ``"voxel"``)`\
`)`\
\
`# blobs$event: summary per blob (duration, peak area, cumulative intensity)`\
`# blobs$daily: daily progression (area, centroid, bounding box)`\
`# blobs$voxel: full 3D footprint (for spatial maps)`

### Detrended climatology

\
`# Remove linear warming trend before computing climatology`\
`# (Jacox et al. 2020 approach)`\
[`ts2clm3`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)`(``sst_file``, name ``=`` ``"benguela_detrended"``,`\
`        climatologyPeriod ``=`` `[`c`](https://rdrr.io/r/base/c.html)`(``"1991-01-01"``, ``"2020-12-31"``)``,`\
`        detrend ``=`` ``TRUE``)`

## API overview

All functions are suffixed with `3` to avoid namespace conflicts with
**`heatwaveR`**:

| Function | Purpose |
|----|----|
| [`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md) | **Primary entry point**. Climatology, detection, and optional categories |
| [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md) | Compute climatology (NetCDF → NetCDF) |
| [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md) | Detect per-pixel events (with optional inline categories) |
| [`detect_blob3()`](https://robwschlegel.github.io/heatwave3/reference/detect_blob3.md) | 3D spatial blob detection |
| [`category3()`](https://robwschlegel.github.io/heatwave3/reference/category3.md) | Hobday et al. (2018) event categories (reads or computes) |
| [`block_average3()`](https://robwschlegel.github.io/heatwave3/reference/block_average3.md) | Yearly aggregation of event metrics |
| [`exceedance3()`](https://robwschlegel.github.io/heatwave3/reference/exceedance3.md) | Static threshold exceedance |
| [`event_line3()`](https://robwschlegel.github.io/heatwave3/reference/event_line3.md) | Per-pixel time series plot |
| [`geom_flame3()`](https://robwschlegel.github.io/heatwave3/reference/geom_flame3.md) | ggplot2 flame polygon geom |
| [`geom_lolli3()`](https://robwschlegel.github.io/heatwave3/reference/geom_lolli3.md) | ggplot2 lollipop geom |
| [`plot_metric3()`](https://robwschlegel.github.io/heatwave3/reference/plot_metric3.md) | Spatial map of event metrics (C++-backed aggregation) |
| [`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md) | Read any product into a data.frame, or export to CSV/RDS/Parquet |

## Vignettes

- [**Getting
  started**](https://robwschlegel.github.io/heatwave3/articles/heatwave3.html).
  Full pipeline walkthrough with spatial blob figures.
- [**How event categories are
  defined**](https://robwschlegel.github.io/heatwave3/articles/category-rules.html).
  The category rules, the reasons for them, and the differences from
  earlier versions and heatwaveR.
- [**NetCDF output
  internals**](https://robwschlegel.github.io/heatwave3/articles/netcdf-output.html).
  Output file structure, CF compliance, and reading in R/Python/CDO.
- [**Performance
  benchmark**](https://robwschlegel.github.io/heatwave3/articles/benchmark.html).
  **`heatwaveR`** versus **`heatwave3`** timing comparison.
- [**Parallel
  performance**](https://robwschlegel.github.io/heatwave3/articles/parallelism.html).
  In-process `std::thread` parallelism versus R-side (PSOCK)
  parallelism, with per-platform setup and a comparison against the
  retired OpenMP backend.

## Citation

If you use **`heatwave3`** in published research, please cite:

- Hobday, A.J., et al. (2016). A hierarchical approach to defining
  marine heatwaves. *Progress in Oceanography*, 141, 227–238.
  [https://doi.org/10.1016/j.pocean.2015.12.014](https://doi.org/10.1016/j.pocean.2015.12.014)
- Hobday, A.J., et al. (2018). Categorizing and naming marine heatwaves.
  *Oceanography*, 31(2), 162–173.
  [https://doi.org/10.5670/oceanog.2018.205](https://doi.org/10.5670/oceanog.2018.205)
- Schlegel, R. W., & Smit, A. J. (2018). heatwaveR: A central algorithm
  for the detection of heatwaves and cold-spells. *Journal of Open
  Source Software*, 3(27), 821.
  [https://doi.org/10.21105/joss.00821](https://doi.org/10.21105/joss.00821)

## Code of Conduct

Please note that the **`heatwave3`** project is released with a
[Contributor Code of
Conduct](https://contributor-covenant.org/version/2/1/CODE_OF_CONDUCT.html).
By contributing to this project, you agree to abide by its terms.
