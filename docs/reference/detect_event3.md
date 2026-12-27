# Detect marine heatwave events in gridded data

Detects marine heatwave (or cold-spell) events for each pixel in a
gridded dataset, using climatologies computed by
[`ts2clm3`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md).
This is the gridded equivalent of
[`heatwaveR::detect_event()`](https://robwschlegel.github.io/heatwaveR/reference/detect_event.html).

## Usage

``` r
detect_event3(
  file_in,
  name,
  clim_file = NULL,
  var_name = NULL,
  lon_range = NULL,
  lat_range = NULL,
  time_range = NULL,
  minDuration = 5L,
  minDuration2 = minDuration,
  joinAcrossGaps = TRUE,
  maxGap = 2L,
  maxGap2 = maxGap,
  threshClim2 = NULL,
  threshClim2_var_name = NULL,
  coldSpells = FALSE,
  category = FALSE,
  hemisphere = "south",
  roundRes = 4L,
  daily = c("none", "also", "only"),
  slim = FALSE,
  protoEvent = FALSE,
  n_threads = NULL,
  compression = 1L,
  skip_bad_files = FALSE,
  quiet = FALSE,
  pctile = NULL,
  roundVal = 4L
)
```

## Arguments

- file_in:

  Path to the input NetCDF file containing SST data. May also be a
  character vector of file paths or a directory path containing daily
  `.nc`/`.nc4` files.

- name:

  Output base name (a path stem). Events are written to
  `paste0(name, "_events.nc")`; the per-day products use
  `"_events_daily.nc"` and `"_protoevents.nc"`. The directory must
  exist. A vector of names, or of `pctile`, runs several analyses; see
  *Several analyses*.

- clim_file:

  Path to the climatology NetCDF from
  [`ts2clm3`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md).
  When `NULL` (the default), `paste0(name, "_clim.nc")` is used. May be
  a vector, one for each `name`.

- var_name:

  Name of the SST variable. If `NULL`, auto-detected.

- lon_range, lat_range:

  Optional numeric vectors of length 2, `c(min, max)`: detect events
  only in this part of the climatology's grid, so one climatology (e.g.
  global) can serve regional runs. The results equal those of a
  climatology made for the region alone. If `NULL` (the default), the
  climatology's whole longitude (latitude) extent is used.

- time_range:

  Optional character vector of length 2, `c("start", "end")`: detect
  events only in this period of the SST (single-file input only). If
  `NULL`, all time steps are used.

- minDuration:

  Minimum duration (days) for an event. Default `5`.

- minDuration2:

  Minimum duration for events that also satisfy `threshClim2`. Used only
  when `threshClim2` is supplied.

- joinAcrossGaps:

  Logical. Join events separated by short gaps? Default `TRUE`.

- maxGap:

  Maximum gap length (days) to join across. Default `2`.

- maxGap2:

  Maximum gap length for the secondary `threshClim2` criterion. Used
  only when `threshClim2` is supplied.

- threshClim2:

  Optional gridded NetCDF logical criterion for the secondary event
  pass, equivalent to
  [`heatwaveR::detect_event()`](https://robwschlegel.github.io/heatwaveR/reference/detect_event.html)'s
  `threshClim2`. The file must align with `file_in`; non-zero and
  non-missing values are treated as `TRUE`. May be a single NetCDF file,
  a vector of files, or a directory of daily `.nc`/`.nc4` files.

- threshClim2_var_name:

  Name of the secondary criterion variable. If `NULL`, it is
  auto-detected.

- coldSpells:

  Logical. Detect cold-spells instead of heatwaves? Default `FALSE`. May
  be a vector, one for each `name` or `pctile`.

- category:

  Logical. Compute Hobday et al. (2018) severity categories (I Moderate
  through IV Extreme) inline during detection? Categories are written to
  the event NetCDF as additional variables. Default `FALSE`.

- hemisphere:

  Character. Season-naming convention: `"south"` (default, austral: DJF
  = Summer) or `"north"` (boreal: DJF = Winter). Only used when
  `category = TRUE`.

- roundRes:

  Number of decimal places for rounding event metrics. Default `4`.

- daily:

  Per-day output control, one of `"none"` (default; only the event
  table), `"also"` (event table plus a per-day NetCDF), or `"only"`
  (per-day NetCDF, no event table). The per-day product is written to
  `paste0(name, "_events_daily.nc")` and contains `temp`, `seas`,
  `thresh`, `intensity` (`temp - seas`), `event`, `event_no`, and the
  daily Hobday (2018) `category` (1 = I Moderate ... 4 = IV Extreme) on
  event days above the threshold; other days, including short
  exceedances that are not events, have no category (stored as 0, read
  as `NA`).

- slim:

  Logical. With `daily = "also"` or `"only"`, write only `intensity` and
  `category` to the per-day file (no `temp`, `seas`, `thresh`, `event`
  or `event_no`): about half the size, and quicker to write. The dropped
  variables can be rebuilt from the SST and climatology files. Default
  `FALSE`.

- protoEvent:

  Logical. Write the per-day proto-event series to
  `paste0(name, "_protoevents.nc")` instead of the event table,
  mirroring `heatwaveR::detect_event(protoEvents = TRUE)`. Variables:
  `temp`, `seas`, `thresh`, `threshCriterion`, `durationCriterion`,
  `event`, `event_no`. Mutually exclusive with `daily`. Default `FALSE`.

- n_threads:

  Number of threads for parallel computation. Default `NULL`: the
  session default, half the available cores unless changed with
  [`setHW3threads`](https://robwschlegel.github.io/heatwave3/reference/getHW3threads.md)
  or the `R_HEATWAVE3_NUM_THREADS` environment variable.

- compression:

  Integer from 0 to 9. zlib compression level of the NetCDF output: 1
  (the default) compresses fastest, 9 gives the smallest files (a few
  percent smaller), and 0 writes uncompressed files, which are several
  times larger but much quicker to write. Gridded outputs are compressed
  on `n_threads` threads when heatwave3 was built with HDF5.

- skip_bad_files:

  Logical. For multi-file inputs, skip unreadable files or files with
  mismatched grids instead of failing. Default `FALSE`.

- quiet:

  Logical. Suppress all console output: the progress messages from the
  computation and the post-computation summary (head, tail, and summary
  statistics of each product written)? Warnings, such as skipped files,
  are still shown. Default `FALSE`.

- pctile:

  Percentile of the threshold to use. Needed only when `clim_file` holds
  several (see
  [`ts2clm3`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md));
  `NULL` (the default) uses the only one. May be a vector: one for each
  `name`, or several for one `name` (see *Several analyses*).

- roundVal:

  Decimal places of the category limits (see
  [`category3`](https://robwschlegel.github.io/heatwave3/reference/category3.md)).
  Default `4`.

## Value

Invisibly returns a named character vector of the NetCDF files written
(a subset of `events`, `daily`, `protoevents`), or a list of these, one
for each `name`, when there are several. With several `pctile`s for one
`name`, the event tables are named `events_p90`, `events_p10`, etc. Use
[`hw3_export`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)
to read any of them into a `data.frame` or to export to CSV/RDS/Parquet.

## Several analyses

Heatwaves and cold-spells (or any set of percentiles) can be detected
from one read of the SST, in two ways. Every other argument applies to
all analyses, and the results are identical to those of separate calls.

With one `name` and several `pctile`s (and one `coldSpells` for all or
one for each), the per-day values that do not depend on the percentile
are computed and stored only once. The climatology file must hold every
percentile. Each has its own event table,
`paste0(name, "_p90_events.nc")` etc., and all share one per-day file,
in which `temp`, `seas` and `intensity` appear once and the other
variables once for each percentile: `category_p90`, `category_p10`,
`event_p90`, etc.

With several `name`s, each has its own files. Give `clim_file`, `pctile`
and `coldSpells` either one value for all or one for each. The
climatologies must be on the same grid.

## Examples

``` r
# \donttest{
sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
stem <- file.path(tempdir(), "demo")

ts2clm3(sst_file, name = stem,
        climatologyPeriod = c("1982-01-01", "2011-12-31"))
#> Reading SST data from heatwave3/extdata/sst_test.nc...
#> Grid: 2 lon x 3 lat x 14276 time = 6 pixels
#> Computing climatology with 1 thread(s)...
#> 
  1/6 pixels (16%)
  2/6 pixels (33%)
  3/6 pixels (50%)
  4/6 pixels (66%)
  5/6 pixels (83%)
  6/6 pixels (100%)
#> Writing climatology to /tmp/demo_clim.nc...
#> Done.
#> 
#> ------------------------------------------------------------------
#> Climatology written to: /tmp/demo_clim.nc
#> Rows (long format): 2,196   grid: 2 lon x 3 lat
#> 
#> Head:
#>      lon     lat doy     seas   thresh
#> 1 26.525 -34.125   1 294.4175 295.9932
#> 2 26.525 -34.125   2 294.4615 296.0291
#> 3 26.525 -34.125   3 294.5055 296.0700
#> 4 26.525 -34.125   4 294.5491 296.1114
#> 5 26.525 -34.125   5 294.5922 296.1533
#> 
#> Tail:
#>         lon     lat doy     seas   thresh
#> 2192 26.575 -34.025 362 293.5284 295.1877
#> 2193 26.575 -34.025 363 293.5648 295.2171
#> 2194 26.575 -34.025 364 293.6041 295.2490
#> 2195 26.575 -34.025 365 293.6456 295.2806
#> 2196 26.575 -34.025 366 293.6883 295.3129
#> 
#> Summary:
#>   ocean pixels (valid climatology): 6
#>   seas:   291.1 to 295.6
#>   thresh: 292.4 to 297.6
#> 
#> Examine with  hw3_export("/tmp/demo_clim.nc", n = 20)
#> or export with hw3_export("/tmp/demo_clim.nc", file_out = "out.csv")  (.csv/.rds/.parquet)
#> ------------------------------------------------------------------

detect_event3(sst_file, name = stem)                 # demo_events.nc
#> Reading climatology from /tmp/demo_clim.nc...
#> Reading SST data from heatwave3/extdata/sst_test.nc...
#> Grid: 2 lon x 3 lat x 14276 time = 6 pixels
#> Detecting events with 1 thread(s)...
#> 
  1/6 pixels (16%)
  2/6 pixels (33%)
  3/6 pixels (50%)
  4/6 pixels (66%)
  5/6 pixels (83%)
  6/6 pixels (100%)
#> Found 609 events across 6 pixels
#> Writing events to /tmp/demo_events.nc...
#> Done.
#> 
#> ------------------------------------------------------------------
#> Events written to: /tmp/demo_events.nc
#> Rows (long format): 609
#> 
#> Head:
#>      lon     lat pixel_index event_no date_start  date_peak   date_end duration
#> 1 26.525 -34.125           0        1 1982-11-06 1982-11-14 1982-11-24       19
#> 2 26.525 -34.125           0        2 1983-04-19 1983-04-20 1983-04-23        5
#> 3 26.525 -34.125           0        3 1983-05-27 1983-05-30 1983-06-01        6
#> 4 26.525 -34.125           0        4 1983-06-24 1983-06-25 1983-06-30        7
#> 5 26.525 -34.125           0        5 1983-07-10 1983-07-12 1983-07-15        6
#>   intensity_mean intensity_max intensity_var intensity_cumulative
#> 1         2.2099        3.1531        0.5616              41.9874
#> 2         3.4849        3.6150        0.1535              17.4243
#> 3         1.9696        2.0416        0.0668              11.8179
#> 4         1.9655        2.4626        0.3339              13.7587
#> 5         1.5890        1.8050        0.1784               9.5342
#>   intensity_mean_relThresh intensity_max_relThresh intensity_var_relThresh
#> 1                   0.6780                  1.6275                  0.5667
#> 2                   1.6822                  1.8107                  0.1481
#> 3                   0.2178                  0.2885                  0.0702
#> 4                   0.5567                  1.0416                  0.3225
#> 5                   0.2596                  0.4747                  0.1772
#>   intensity_cumulative_relThresh intensity_mean_abs intensity_max_abs
#> 1                        12.8813           295.2789            296.22
#> 2                         8.4110           297.9640            298.10
#> 3                         1.3069           295.6150            295.67
#> 4                         3.8969           294.7100            295.27
#> 5                         1.5575           294.0717            294.29
#>   intensity_var_abs intensity_cumulative_abs rate_onset rate_decline
#> 1            0.5886                  5610.30     0.2375       0.1539
#> 2            0.1573                  1489.82     0.7084       0.3201
#> 3            0.0677                  1773.69     0.0579       0.0985
#> 4            0.3945                  2062.97     0.7383       0.2044
#> 5            0.1824                  1764.43     0.2438       0.1360
#> 
#> Tail:
#>        lon     lat pixel_index event_no date_start  date_peak   date_end
#> 605 26.575 -34.025           5       98 2019-07-07 2019-07-11 2019-07-14
#> 606 26.575 -34.025           5       99 2019-08-30 2019-09-02 2019-09-05
#> 607 26.575 -34.025           5      100 2019-10-21 2019-10-26 2019-11-01
#> 608 26.575 -34.025           5      101 2020-07-05 2020-07-06 2020-07-09
#> 609 26.575 -34.025           5      102 2020-08-24 2020-08-25 2020-08-30
#>     duration intensity_mean intensity_max intensity_var intensity_cumulative
#> 605        8         1.9123        2.6167        0.3509              15.2983
#> 606        7         2.6135        3.2218        0.6238              18.2944
#> 607       12         2.7097        4.2806        0.9613              32.5162
#> 608        5         1.9184        2.4610        0.4567               9.5918
#> 609        7         1.7027        1.8887        0.1673              11.9191
#>     intensity_mean_relThresh intensity_max_relThresh intensity_var_relThresh
#> 605                   0.5331                  1.2395                  0.3545
#> 606                   1.2196                  1.8291                  0.6356
#> 607                   1.2481                  2.8252                  0.9574
#> 608                   0.5193                  1.0566                  0.4505
#> 609                   0.3486                  0.5476                  0.1719
#>     intensity_cumulative_relThresh intensity_mean_abs intensity_max_abs
#> 605                         4.2646           293.7725            294.47
#> 606                         8.5369           293.8743            294.48
#> 607                        14.9767           294.3308            295.87
#> 608                         2.5966           293.8140            294.37
#> 609                         2.4402           292.9757            293.17
#>     intensity_var_abs intensity_cumulative_abs rate_onset rate_decline
#> 605            0.3438                  2350.18     0.3962       0.3769
#> 606            0.6214                  2057.12     0.4158       0.6025
#> 607            0.9940                  3531.97     0.5238       0.4265
#> 608            0.4723                  1469.07     0.6940       0.4588
#> 609            0.1695                  2050.83     0.4821       0.1454
#> 
#> Summary:
#>   events: 609   pixels with events: 6
#>   dates:  1982-11-06 to 2020-09-26
#>   duration (days):     5 to    38
#>   intensity_max:   1.314 to 4.911
#> 
#> Examine with  hw3_export("/tmp/demo_events.nc", n = 20)
#> or export with hw3_export("/tmp/demo_events.nc", file_out = "out.csv")  (.csv/.rds/.parquet)
#> ------------------------------------------------------------------
detect_event3(sst_file, name = stem, daily = "also")  # + demo_events_daily.nc
#> Reading climatology from /tmp/demo_clim.nc...
#> Reading SST data from heatwave3/extdata/sst_test.nc...
#> Grid: 2 lon x 3 lat x 14276 time = 6 pixels
#> Detecting events with 1 thread(s)...
#> 
  1/6 pixels (16%)
  2/6 pixels (33%)
  3/6 pixels (50%)
  4/6 pixels (66%)
  5/6 pixels (83%)
  6/6 pixels (100%)
#> Found 609 events across 6 pixels
#> Writing events to /tmp/demo_events.nc...
#> Done.
#> Writing per-day series to /tmp/demo_events_daily.nc...
#> Done.
#> 
#> ------------------------------------------------------------------
#> Events written to: /tmp/demo_events.nc
#> Rows (long format): 609
#> 
#> Head:
#>      lon     lat pixel_index event_no date_start  date_peak   date_end duration
#> 1 26.525 -34.125           0        1 1982-11-06 1982-11-14 1982-11-24       19
#> 2 26.525 -34.125           0        2 1983-04-19 1983-04-20 1983-04-23        5
#> 3 26.525 -34.125           0        3 1983-05-27 1983-05-30 1983-06-01        6
#> 4 26.525 -34.125           0        4 1983-06-24 1983-06-25 1983-06-30        7
#> 5 26.525 -34.125           0        5 1983-07-10 1983-07-12 1983-07-15        6
#>   intensity_mean intensity_max intensity_var intensity_cumulative
#> 1         2.2099        3.1531        0.5616              41.9874
#> 2         3.4849        3.6150        0.1535              17.4243
#> 3         1.9696        2.0416        0.0668              11.8179
#> 4         1.9655        2.4626        0.3339              13.7587
#> 5         1.5890        1.8050        0.1784               9.5342
#>   intensity_mean_relThresh intensity_max_relThresh intensity_var_relThresh
#> 1                   0.6780                  1.6275                  0.5667
#> 2                   1.6822                  1.8107                  0.1481
#> 3                   0.2178                  0.2885                  0.0702
#> 4                   0.5567                  1.0416                  0.3225
#> 5                   0.2596                  0.4747                  0.1772
#>   intensity_cumulative_relThresh intensity_mean_abs intensity_max_abs
#> 1                        12.8813           295.2789            296.22
#> 2                         8.4110           297.9640            298.10
#> 3                         1.3069           295.6150            295.67
#> 4                         3.8969           294.7100            295.27
#> 5                         1.5575           294.0717            294.29
#>   intensity_var_abs intensity_cumulative_abs rate_onset rate_decline
#> 1            0.5886                  5610.30     0.2375       0.1539
#> 2            0.1573                  1489.82     0.7084       0.3201
#> 3            0.0677                  1773.69     0.0579       0.0985
#> 4            0.3945                  2062.97     0.7383       0.2044
#> 5            0.1824                  1764.43     0.2438       0.1360
#> 
#> Tail:
#>        lon     lat pixel_index event_no date_start  date_peak   date_end
#> 605 26.575 -34.025           5       98 2019-07-07 2019-07-11 2019-07-14
#> 606 26.575 -34.025           5       99 2019-08-30 2019-09-02 2019-09-05
#> 607 26.575 -34.025           5      100 2019-10-21 2019-10-26 2019-11-01
#> 608 26.575 -34.025           5      101 2020-07-05 2020-07-06 2020-07-09
#> 609 26.575 -34.025           5      102 2020-08-24 2020-08-25 2020-08-30
#>     duration intensity_mean intensity_max intensity_var intensity_cumulative
#> 605        8         1.9123        2.6167        0.3509              15.2983
#> 606        7         2.6135        3.2218        0.6238              18.2944
#> 607       12         2.7097        4.2806        0.9613              32.5162
#> 608        5         1.9184        2.4610        0.4567               9.5918
#> 609        7         1.7027        1.8887        0.1673              11.9191
#>     intensity_mean_relThresh intensity_max_relThresh intensity_var_relThresh
#> 605                   0.5331                  1.2395                  0.3545
#> 606                   1.2196                  1.8291                  0.6356
#> 607                   1.2481                  2.8252                  0.9574
#> 608                   0.5193                  1.0566                  0.4505
#> 609                   0.3486                  0.5476                  0.1719
#>     intensity_cumulative_relThresh intensity_mean_abs intensity_max_abs
#> 605                         4.2646           293.7725            294.47
#> 606                         8.5369           293.8743            294.48
#> 607                        14.9767           294.3308            295.87
#> 608                         2.5966           293.8140            294.37
#> 609                         2.4402           292.9757            293.17
#>     intensity_var_abs intensity_cumulative_abs rate_onset rate_decline
#> 605            0.3438                  2350.18     0.3962       0.3769
#> 606            0.6214                  2057.12     0.4158       0.6025
#> 607            0.9940                  3531.97     0.5238       0.4265
#> 608            0.4723                  1469.07     0.6940       0.4588
#> 609            0.1695                  2050.83     0.4821       0.1454
#> 
#> Summary:
#>   events: 609   pixels with events: 6
#>   dates:  1982-11-06 to 2020-09-26
#>   duration (days):     5 to    38
#>   intensity_max:   1.314 to 4.911
#> 
#> Examine with  hw3_export("/tmp/demo_events.nc", n = 20)
#> or export with hw3_export("/tmp/demo_events.nc", file_out = "out.csv")  (.csv/.rds/.parquet)
#> ------------------------------------------------------------------
#> 
#> ------------------------------------------------------------------
#> Daily series written to: /tmp/demo_events_daily.nc
#> Rows (long format): 85,656   grid: 2 lon x 3 lat
#> 
#> Head:
#>      lon     lat          t   temp     seas   thresh intensity event event_no
#> 1 26.525 -34.125 1982-01-01 295.58 294.4175 295.9932    1.1625 FALSE       NA
#> 2 26.525 -34.125 1982-01-02 295.62 294.4615 296.0291    1.1585 FALSE       NA
#> 3 26.525 -34.125 1982-01-03 295.58 294.5055 296.0700    1.0745 FALSE       NA
#> 4 26.525 -34.125 1982-01-04 295.78 294.5491 296.1114    1.2309 FALSE       NA
#> 5 26.525 -34.125 1982-01-05 295.85 294.5922 296.1533    1.2578 FALSE       NA
#>   category
#> 1       NA
#> 2       NA
#> 3       NA
#> 4       NA
#> 5       NA
#> 
#> Tail:
#>          lon     lat          t   temp     seas   thresh intensity event
#> 85652 26.575 -34.025 2021-01-27 290.65 294.5295 296.3604   -3.8795 FALSE
#> 85653 26.575 -34.025 2021-01-28 291.12 294.5434 296.3859   -3.4234 FALSE
#> 85654 26.575 -34.025 2021-01-29 291.69 294.5551 296.4046   -2.8651 FALSE
#> 85655 26.575 -34.025 2021-01-30 293.52 294.5648 296.4204   -1.0448 FALSE
#> 85656 26.575 -34.025 2021-01-31 295.21 294.5736 296.4334    0.6364 FALSE
#>       event_no category
#> 85652       NA       NA
#> 85653       NA       NA
#> 85654       NA       NA
#> 85655       NA       NA
#> 85656       NA       NA
#> 
#> Summary:
#>   dates: 1982-01-01 to 2021-01-31
#>   event-days: 5191
#>   category: 1=4795  2=345  3=3
#> 
#> Examine with  hw3_export("/tmp/demo_events_daily.nc", n = 20)
#> or export with hw3_export("/tmp/demo_events_daily.nc", file_out = "out.csv")  (.csv/.rds/.parquet)
#> ------------------------------------------------------------------

# Heatwaves and cold-spells, reading the SST once
ts2clm3(sst_file, name = stem, pctile = c(90, 10),
        climatologyPeriod = c("1982-01-01", "2011-12-31"))
#> Reading SST data from heatwave3/extdata/sst_test.nc...
#> Grid: 2 lon x 3 lat x 14276 time = 6 pixels
#> Computing climatology with 1 thread(s)...
#> 
  1/6 pixels (16%)
  2/6 pixels (33%)
  3/6 pixels (50%)
  4/6 pixels (66%)
  5/6 pixels (83%)
  6/6 pixels (100%)
#> Writing climatology to /tmp/demo_clim.nc...
#> Done.
#> 
#> ------------------------------------------------------------------
#> Climatology written to: /tmp/demo_clim.nc
#> Rows (long format): 2,196   grid: 2 lon x 3 lat
#> 
#> Head:
#>      lon     lat doy     seas thresh_p90 thresh_p10
#> 1 26.525 -34.125   1 294.4175   295.9932   292.6069
#> 2 26.525 -34.125   2 294.4615   296.0291   292.6500
#> 3 26.525 -34.125   3 294.5055   296.0700   292.6917
#> 4 26.525 -34.125   4 294.5491   296.1114   292.7345
#> 5 26.525 -34.125   5 294.5922   296.1533   292.7736
#> 
#> Tail:
#>         lon     lat doy     seas thresh_p90 thresh_p10
#> 2192 26.575 -34.025 362 293.5284   295.1877   291.6923
#> 2193 26.575 -34.025 363 293.5648   295.2171   291.7211
#> 2194 26.575 -34.025 364 293.6041   295.2490   291.7575
#> 2195 26.575 -34.025 365 293.6456   295.2806   291.8012
#> 2196 26.575 -34.025 366 293.6883   295.3129   291.8445
#> 
#> Summary:
#>   ocean pixels (valid climatology): 6
#>   seas:   291.1 to 295.6
#>   thresh_p90: 292.4 to 297.6
#>   thresh_p10: 289.7 to 293.5
#> 
#> Examine with  hw3_export("/tmp/demo_clim.nc", n = 20)
#> or export with hw3_export("/tmp/demo_clim.nc", file_out = "out.csv")  (.csv/.rds/.parquet)
#> ------------------------------------------------------------------
detect_event3(sst_file, name = stem, pctile = c(90, 10),
              coldSpells = c(FALSE, TRUE), daily = "also")
#> Reading climatology from /tmp/demo_clim.nc...
#> Reading climatology from /tmp/demo_clim.nc...
#> Reading SST data from heatwave3/extdata/sst_test.nc...
#> Analysis 1 of 2
#> Grid: 2 lon x 3 lat x 14276 time = 6 pixels
#> Detecting events with 1 thread(s)...
#> 
  1/6 pixels (16%)
  2/6 pixels (33%)
  3/6 pixels (50%)
  4/6 pixels (66%)
  5/6 pixels (83%)
  6/6 pixels (100%)
#> Found 609 events across 6 pixels
#> Writing events to /tmp/demo_p90_events.nc...
#> Done.
#> Writing per-day series to /tmp/demo_events_daily.nc...
#> Done.
#> Analysis 2 of 2
#> Grid: 2 lon x 3 lat x 14276 time = 6 pixels
#> Detecting events with 1 thread(s)...
#> 
  1/6 pixels (16%)
  2/6 pixels (33%)
  3/6 pixels (50%)
  4/6 pixels (66%)
  5/6 pixels (83%)
  6/6 pixels (100%)
#> Found 627 events across 6 pixels
#> Writing events to /tmp/demo_p10_events.nc...
#> Done.
#> Writing per-day series to /tmp/demo_events_daily.nc...
#> Done.
#> 
#> ------------------------------------------------------------------
#> Events written to: /tmp/demo_p90_events.nc
#> Rows (long format): 609
#> 
#> Head:
#>      lon     lat pixel_index event_no date_start  date_peak   date_end duration
#> 1 26.525 -34.125           0        1 1982-11-06 1982-11-14 1982-11-24       19
#> 2 26.525 -34.125           0        2 1983-04-19 1983-04-20 1983-04-23        5
#> 3 26.525 -34.125           0        3 1983-05-27 1983-05-30 1983-06-01        6
#> 4 26.525 -34.125           0        4 1983-06-24 1983-06-25 1983-06-30        7
#> 5 26.525 -34.125           0        5 1983-07-10 1983-07-12 1983-07-15        6
#>   intensity_mean intensity_max intensity_var intensity_cumulative
#> 1         2.2099        3.1531        0.5616              41.9874
#> 2         3.4849        3.6150        0.1535              17.4243
#> 3         1.9696        2.0416        0.0668              11.8179
#> 4         1.9655        2.4626        0.3339              13.7587
#> 5         1.5890        1.8050        0.1784               9.5342
#>   intensity_mean_relThresh intensity_max_relThresh intensity_var_relThresh
#> 1                   0.6780                  1.6275                  0.5667
#> 2                   1.6822                  1.8107                  0.1481
#> 3                   0.2178                  0.2885                  0.0702
#> 4                   0.5567                  1.0416                  0.3225
#> 5                   0.2596                  0.4747                  0.1772
#>   intensity_cumulative_relThresh intensity_mean_abs intensity_max_abs
#> 1                        12.8813           295.2789            296.22
#> 2                         8.4110           297.9640            298.10
#> 3                         1.3069           295.6150            295.67
#> 4                         3.8969           294.7100            295.27
#> 5                         1.5575           294.0717            294.29
#>   intensity_var_abs intensity_cumulative_abs rate_onset rate_decline
#> 1            0.5886                  5610.30     0.2375       0.1539
#> 2            0.1573                  1489.82     0.7084       0.3201
#> 3            0.0677                  1773.69     0.0579       0.0985
#> 4            0.3945                  2062.97     0.7383       0.2044
#> 5            0.1824                  1764.43     0.2438       0.1360
#> 
#> Tail:
#>        lon     lat pixel_index event_no date_start  date_peak   date_end
#> 605 26.575 -34.025           5       98 2019-07-07 2019-07-11 2019-07-14
#> 606 26.575 -34.025           5       99 2019-08-30 2019-09-02 2019-09-05
#> 607 26.575 -34.025           5      100 2019-10-21 2019-10-26 2019-11-01
#> 608 26.575 -34.025           5      101 2020-07-05 2020-07-06 2020-07-09
#> 609 26.575 -34.025           5      102 2020-08-24 2020-08-25 2020-08-30
#>     duration intensity_mean intensity_max intensity_var intensity_cumulative
#> 605        8         1.9123        2.6167        0.3509              15.2983
#> 606        7         2.6135        3.2218        0.6238              18.2944
#> 607       12         2.7097        4.2806        0.9613              32.5162
#> 608        5         1.9184        2.4610        0.4567               9.5918
#> 609        7         1.7027        1.8887        0.1673              11.9191
#>     intensity_mean_relThresh intensity_max_relThresh intensity_var_relThresh
#> 605                   0.5331                  1.2395                  0.3545
#> 606                   1.2196                  1.8291                  0.6356
#> 607                   1.2481                  2.8252                  0.9574
#> 608                   0.5193                  1.0566                  0.4505
#> 609                   0.3486                  0.5476                  0.1719
#>     intensity_cumulative_relThresh intensity_mean_abs intensity_max_abs
#> 605                         4.2646           293.7725            294.47
#> 606                         8.5369           293.8743            294.48
#> 607                        14.9767           294.3308            295.87
#> 608                         2.5966           293.8140            294.37
#> 609                         2.4402           292.9757            293.17
#>     intensity_var_abs intensity_cumulative_abs rate_onset rate_decline
#> 605            0.3438                  2350.18     0.3962       0.3769
#> 606            0.6214                  2057.12     0.4158       0.6025
#> 607            0.9940                  3531.97     0.5238       0.4265
#> 608            0.4723                  1469.07     0.6940       0.4588
#> 609            0.1695                  2050.83     0.4821       0.1454
#> 
#> Summary:
#>   events: 609   pixels with events: 6
#>   dates:  1982-11-06 to 2020-09-26
#>   duration (days):     5 to    38
#>   intensity_max:   1.314 to 4.911
#> 
#> Examine with  hw3_export("/tmp/demo_p90_events.nc", n = 20)
#> or export with hw3_export("/tmp/demo_p90_events.nc", file_out = "out.csv")  (.csv/.rds/.parquet)
#> ------------------------------------------------------------------
#> 
#> ------------------------------------------------------------------
#> Events written to: /tmp/demo_p10_events.nc
#> Rows (long format): 627
#> 
#> Head:
#>      lon     lat pixel_index event_no date_start  date_peak   date_end duration
#> 1 26.525 -34.125           0        1 1982-09-20 1982-09-23 1982-09-29       10
#> 2 26.525 -34.125           0        2 1982-10-28 1982-10-30 1982-11-01        5
#> 3 26.525 -34.125           0        3 1983-09-03 1983-09-04 1983-09-07        5
#> 4 26.525 -34.125           0        4 1984-06-28 1984-07-01 1984-07-03        6
#> 5 26.525 -34.125           0        5 1984-11-07 1984-11-09 1984-11-13        7
#>   intensity_mean intensity_max intensity_var intensity_cumulative
#> 1        -1.8437       -2.3530        0.3055             -18.4372
#> 2        -2.0021       -2.3267        0.3010             -10.0104
#> 3        -1.7907       -2.0285        0.1660              -8.9534
#> 4        -1.8132       -1.9893        0.1363             -10.8792
#> 5        -2.9063       -3.8362        0.7079             -20.3443
#>   intensity_mean_relThresh intensity_max_relThresh intensity_var_relThresh
#> 1                  -0.3823                 -0.8692                  0.2915
#> 2                  -0.4205                 -0.7469                  0.3065
#> 3                  -0.2186                 -0.4693                  0.1768
#> 4                  -0.2330                 -0.4052                  0.1342
#> 5                  -1.2051                 -2.1467                  0.7191
#>   intensity_cumulative_relThresh intensity_mean_abs intensity_max_abs
#> 1                        -3.8230           290.1200            289.61
#> 2                        -2.1023           290.3660            290.03
#> 3                        -1.0929           290.0880            289.85
#> 4                        -1.3982           290.8317            290.64
#> 5                        -8.4357           289.9743            289.00
#>   intensity_var_abs intensity_cumulative_abs rate_onset rate_decline
#> 1            0.3053                  2901.20    -0.2302      -0.1485
#> 2            0.3258                  1451.83    -0.5317      -0.3266
#> 3            0.1663                  1450.44    -0.4247      -0.1667
#> 4            0.1729                  1744.99    -0.2150      -0.1068
#> 5            0.7584                  2029.82    -0.7964      -0.4655
#> 
#> Tail:
#>        lon     lat pixel_index event_no date_start  date_peak   date_end
#> 623 26.575 -34.025           5      104 2019-12-28 2019-12-29 2020-01-02
#> 624 26.575 -34.025           5      105 2020-02-28 2020-03-08 2020-03-10
#> 625 26.575 -34.025           5      106 2020-09-11 2020-09-12 2020-09-16
#> 626 26.575 -34.025           5      107 2021-01-15 2021-01-16 2021-01-19
#> 627 26.575 -34.025           5      108 2021-01-24 2021-01-27 2021-01-29
#>     duration intensity_mean intensity_max intensity_var intensity_cumulative
#> 623        6        -2.3287       -2.6641        0.2516             -13.9720
#> 624       12        -3.4717       -4.5428        0.5643             -41.6598
#> 625        6        -2.6812       -3.1970        0.5731             -16.0870
#> 626        5        -2.5559       -3.4278        0.5367             -12.7795
#> 627        6        -3.3675       -3.8795        0.4707             -20.2050
#>     intensity_mean_relThresh intensity_max_relThresh intensity_var_relThresh
#> 623                  -0.4847                 -0.8175                  0.2506
#> 624                  -1.4158                 -2.5011                  0.5704
#> 625                  -1.1723                 -1.6803                  0.5658
#> 626                  -0.4760                 -1.3685                  0.5439
#> 627                  -1.1347                 -1.6421                  0.4709
#>     intensity_cumulative_relThresh intensity_mean_abs intensity_max_abs
#> 623                        -2.9080           291.3400            290.94
#> 624                       -16.9900           290.9008            289.80
#> 625                        -7.0338           288.6250            288.10
#> 626                        -2.3801           291.7280            290.83
#> 627                        -6.8082           291.1500            290.65
#>     intensity_var_abs intensity_cumulative_abs rate_onset rate_decline
#> 623            0.2877                  1748.04    -0.6050      -0.1600
#> 624            0.5750                  3490.81    -0.2105      -0.8745
#> 625            0.5826                  1731.75    -0.8687      -0.3902
#> 626            0.5472                  1458.64    -1.4190      -0.5403
#> 627            0.4696                  1746.90    -0.6844      -0.7698
#> 
#> Summary:
#>   events: 627   pixels with events: 6
#>   dates:  1982-09-20 to 2021-01-29
#>   duration (days):     5 to    28
#>   intensity_max:   -6.631 to -1.617
#> 
#> Examine with  hw3_export("/tmp/demo_p10_events.nc", n = 20)
#> or export with hw3_export("/tmp/demo_p10_events.nc", file_out = "out.csv")  (.csv/.rds/.parquet)
#> ------------------------------------------------------------------
#> 
#> ------------------------------------------------------------------
#> Daily series written to: /tmp/demo_events_daily.nc
#> Rows (long format): 85,656   grid: 2 lon x 3 lat
#> 
#> Head:
#>      lon     lat          t   temp     seas intensity thresh_p90 event_p90
#> 1 26.525 -34.125 1982-01-01 295.58 294.4175    1.1625   295.9932     FALSE
#> 2 26.525 -34.125 1982-01-02 295.62 294.4615    1.1585   296.0291     FALSE
#> 3 26.525 -34.125 1982-01-03 295.58 294.5055    1.0745   296.0700     FALSE
#> 4 26.525 -34.125 1982-01-04 295.78 294.5491    1.2309   296.1114     FALSE
#> 5 26.525 -34.125 1982-01-05 295.85 294.5922    1.2578   296.1533     FALSE
#>   event_no_p90 category_p90 thresh_p10 event_p10 event_no_p10 category_p10
#> 1           NA           NA   292.6069     FALSE           NA           NA
#> 2           NA           NA   292.6500     FALSE           NA           NA
#> 3           NA           NA   292.6917     FALSE           NA           NA
#> 4           NA           NA   292.7345     FALSE           NA           NA
#> 5           NA           NA   292.7736     FALSE           NA           NA
#> 
#> Tail:
#>          lon     lat          t   temp     seas intensity thresh_p90 event_p90
#> 85652 26.575 -34.025 2021-01-27 290.65 294.5295   -3.8795   296.3604     FALSE
#> 85653 26.575 -34.025 2021-01-28 291.12 294.5434   -3.4234   296.3859     FALSE
#> 85654 26.575 -34.025 2021-01-29 291.69 294.5551   -2.8651   296.4046     FALSE
#> 85655 26.575 -34.025 2021-01-30 293.52 294.5648   -1.0448   296.4204     FALSE
#> 85656 26.575 -34.025 2021-01-31 295.21 294.5736    0.6364   296.4334     FALSE
#>       event_no_p90 category_p90 thresh_p10 event_p10 event_no_p10 category_p10
#> 85652           NA           NA   292.2921      TRUE          108            1
#> 85653           NA           NA   292.2978      TRUE          108            1
#> 85654           NA           NA   292.2992      TRUE          108            1
#> 85655           NA           NA   292.3010     FALSE           NA           NA
#> 85656           NA           NA   292.3027     FALSE           NA           NA
#> 
#> Summary:
#>   dates: 1982-01-01 to 2021-01-31
#>   event-days_p90: 5191
#>   event-days_p10: 4885
#>   category_p90: 1=4795  2=345  3=3
#>   category_p10: 1=4278  2=559  3=20
#> 
#> Examine with  hw3_export("/tmp/demo_events_daily.nc", n = 20)
#> or export with hw3_export("/tmp/demo_events_daily.nc", file_out = "out.csv")  (.csv/.rds/.parquet)
#> ------------------------------------------------------------------
# }
```
