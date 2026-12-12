# NetCDF output internals

## Overview

heatwave3 produces two types of NetCDF output files:

1.  **Climatology file** (from
    [`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md)),
    holding seasonal and threshold climatologies per pixel per
    day-of-year
2.  **Event file** (from
    [`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)),
    holding detected events stored as a CF ragged array

Both files target CF-1.8 compliance and can be read by any
NetCDF-capable tool (R ncdf4, Python xarray/netCDF4, CDO, ncdump,
Panoply).

## Storage of real values

The climatology (`seas`, `thresh`, `var`) and the event metrics are
stored as packed 32-bit integers, as the CF conventions describe. Each
variable has a `scale_factor` of 10^-d, where d is the fewest decimals
that hold every value of that variable exactly (4 with the default
`roundClm` and `roundRes`; 0 for the whole percentages `p_moderate` to
`p_extreme`), and missing values are stored as `_FillValue`. heatwave3
decodes these by division, which returns exactly the values it computed,
so the files are about a quarter (climatology) and a third (events) of
their size as doubles with no change in any result. A variable that
cannot be packed exactly is stored as double: values that are not
rounded (`roundClm = FALSE`), or values beyond the int32 range (about
±214,748 with 4 decimals, such as the cumulative absolute intensity of
an event longer than about two years with temperatures in kelvin).
Coordinates, dates and the per-day files are stored as before.

Other tools unpack these values automatically, by multiplying by
`scale_factor`. The result can differ from heatwave3’s value in the last
bit (a relative difference of about 1e-16); `round(x, 4)` restores it
exactly. This matters only where values are compared for exact equality,
or written back to a file that heatwave3 reads again: read them with
heatwave3
([`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)),
or copy them as stored (in xarray, `mask_and_scale = False`).

## Climatology file structure

Produced by
[`ts2clm3()`](https://robwschlegel.github.io/heatwave3/reference/ts2clm3.md).
Contains the 366-day climatological cycle for each pixel.

### Dimensions

| Dimension | Size | Description                             |
|-----------|------|-----------------------------------------|
| `lon`     | nlon | Longitude grid points                   |
| `lat`     | nlat | Latitude grid points                    |
| `doy`     | 366  | Day of year (1–366, including leap day) |

### Variables

| Variable | Dimensions | Units | Description |
|----|----|----|----|
| `lon` | (lon) | degrees_east | Longitude coordinate |
| `lat` | (lat) | degrees_north | Latitude coordinate |
| `doy` | (doy) | none | Day of year index |
| `seas` | (lon, lat, doy) | degC | Seasonal mean climatology |
| `thresh` | (lon, lat, doy) | degC | Threshold climatology (such as the 90th percentile) |
| `var` | (lon, lat, doy) | degC | Variance climatology (optional, if `var = TRUE`) |

A file computed for several percentiles, e.g. `pctile = c(90, 10)` with
one `name`, holds one threshold for each instead of `thresh`:
`thresh_p90` and `thresh_p10`, each with its percentile in a `pctile`
attribute.

### Global attributes

| Attribute | Example | Description |
|----|----|----|
| `Conventions` | CF-1.8 | CF compliance level |
| `created_by` | heatwave3 | Package identifier |
| `source_file` | /path/to/sst.nc | Input SST file |
| `climatologyPeriod_start` | 1982-01-01 | Baseline start |
| `climatologyPeriod_end` | 2011-12-31 | Baseline end |
| `pctile` | 90 | Percentile of the threshold (several values for several thresholds) |
| `windowHalfWidth` | 5 | Sliding window half-width |
| `smoothPercentileWidth` | 31 | Rolling mean smoothing width |

### Reading in R

\
[`library`](https://rdrr.io/r/base/library.html)`(`[`ncdf4`](https://cirrus.ucsd.edu/~pierce/ncdf/)`)`\
`nc`` ``<-`` `[`nc_open`](https://rdrr.io/pkg/ncdf4/man/nc_open.html)`(``"clim_output.nc"``)`\
\
`lon`` ``<-`` `[`ncvar_get`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)`(``nc``, ``"lon"``)`\
`lat`` ``<-`` `[`ncvar_get`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)`(``nc``, ``"lat"``)`\
`seas`` ``<-`` `[`ncvar_get`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)`(``nc``, ``"seas"``)``    ``# [doy, lat, lon] in R`\
`thresh`` ``<-`` `[`ncvar_get`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)`(``nc``, ``"thresh"``)`\
\
`# Extract DOY 1 map`\
`seas_jan1`` ``<-`` ``seas``[``1``, , ``]`\
\
[`nc_close`](https://rdrr.io/pkg/ncdf4/man/nc_close.html)`(``nc``)`

### Reading in Python

``` python
import xarray as xr

ds = xr.open_dataset("clim_output.nc")
ds["seas"].sel(doy=1).plot()
```

### Reading with CDO

``` bash
# Extract seasonal climatology as a time series (366 steps)
cdo selvar,seas clim_output.nc seas_only.nc
```

## Event file structure

Produced by
[`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md).
Uses a **flat event dimension**, where each row represents one detected
event at one pixel. This avoids padding to a maximum number of events
per pixel and keeps the file compact.

### Dimensions

| Dimension | Size | Description                              |
|-----------|------|------------------------------------------|
| `event`   | N    | Total number of events across all pixels |

### Coordinate variables

| Variable      | Type   | Description                                     |
|---------------|--------|-------------------------------------------------|
| `lon`         | double | Longitude of the pixel where the event occurred |
| `lat`         | double | Latitude of the pixel                           |
| `pixel_index` | int    | Linear pixel index (ilon × nlat + ilat)         |

### Event metric variables

All have dimension `(event)`:

| Variable | Units | Description |
|----|----|----|
| `event_no` | none | Event number within the pixel |
| `date_start` | days since ref | Start date |
| `date_peak` | days since ref | Peak date |
| `date_end` | days since ref | End date |
| `duration` | days | Event duration |
| `intensity_mean` | degC | Mean intensity (rel. to seasonal climatology) |
| `intensity_max` | degC | Maximum (peak) intensity |
| `intensity_var` | degC | Intensity variability (std. dev.) |
| `intensity_cumulative` | degC days | Cumulative intensity |
| `intensity_mean_relThresh` | degC | Mean intensity (rel. to threshold) |
| `intensity_max_relThresh` | degC | Max intensity (rel. to threshold) |
| `intensity_var_relThresh` | degC | Variability (rel. to threshold) |
| `intensity_cumulative_relThresh` | degC days | Cumulative (rel. to threshold) |
| `intensity_mean_abs` | degC | Mean absolute temperature |
| `intensity_max_abs` | degC | Max absolute temperature |
| `intensity_var_abs` | degC | Absolute temperature variability |
| `intensity_cumulative_abs` | degC days | Cumulative absolute temperature |
| `rate_onset` | degC/day | Rate of onset |
| `rate_decline` | degC/day | Rate of decline |

### Date encoding

Date fields (`date_start`, `date_peak`, `date_end`) are stored as
integer offsets in units of `"days since YYYY-MM-DD"`, where the
reference date is the first time step of the input SST file. To convert
to actual dates:

\
[`library`](https://rdrr.io/r/base/library.html)`(`[`ncdf4`](https://cirrus.ucsd.edu/~pierce/ncdf/)`)`\
`nc`` ``<-`` `[`nc_open`](https://rdrr.io/pkg/ncdf4/man/nc_open.html)`(``"event_output.nc"``)`\
\
`# Read date_start and convert to Date`\
`ds`` ``<-`` `[`ncvar_get`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)`(``nc``, ``"date_start"``)`\
`ds_units`` ``<-`` `[`ncatt_get`](https://rdrr.io/pkg/ncdf4/man/ncatt_get.html)`(``nc``, ``"date_start"``, ``"units"``)``$``value`\
`ref_date`` ``<-`` `[`as.Date`](https://rdrr.io/r/base/as.Date.html)`(`[`sub`](https://rdrr.io/r/base/grep.html)`(``"days since "``, ``""``, ``ds_units``)``)`\
`start_dates`` ``<-`` ``ref_date`` ``+`` ``ds`\
\
`# Read event metrics`\
`i_max`` ``<-`` `[`ncvar_get`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)`(``nc``, ``"intensity_max"``)`\
`duration`` ``<-`` `[`ncvar_get`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)`(``nc``, ``"duration"``)`\
`event_lon`` ``<-`` `[`ncvar_get`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)`(``nc``, ``"lon"``)`\
`event_lat`` ``<-`` `[`ncvar_get`](https://rdrr.io/pkg/ncdf4/man/ncvar_get.html)`(``nc``, ``"lat"``)`\
\
[`nc_close`](https://rdrr.io/pkg/ncdf4/man/nc_close.html)`(``nc``)`

### Global attributes

| Attribute          | Description                       |
|--------------------|-----------------------------------|
| `Conventions`      | CF-1.8                            |
| `source_file`      | Path to the input SST file        |
| `climatology_file` | Path to the climatology file used |
| `minDuration`      | Minimum event duration setting    |
| `maxGap`           | Maximum gap setting               |
| `coldSpells`       | 0 or 1                            |
| `pctile`           | Percentile of the threshold used  |

## Several percentiles

With several percentiles for one `name`,
e.g. `pctile = c(90, 10), coldSpells = c(FALSE, TRUE)`,
[`detect_event3()`](https://robwschlegel.github.io/heatwave3/reference/detect_event3.md)
and
[`detect3()`](https://robwschlegel.github.io/heatwave3/reference/detect3.md)
write one event file for each (`<name>_p90_events.nc`,
`<name>_p10_events.nc`) and one shared per-day file. That file holds
`temp`, `seas` and `intensity` once, and the other variables once for
each percentile (`category_p90`, `category_p10`, etc.), with its
percentile and event type in the attributes `pctile` and `coldSpells`.

## CF compliance notes

heatwave3 output files aim for CF-1.8 compliance:

**Compliant:**

- `Conventions` global attribute set to “CF-1.8”
- Coordinate variables have `units` (`degrees_east`, `degrees_north`)
- Coordinate variables have `axis` attributes (X, Y, T)
- Data variables have `long_name` and `units`
- Date variables use CF time encoding (`days since ...`)
- NetCDF-4 format with compression (deflate level 4)

**Best-effort (not strictly required by CF):**

- The event file uses a flat dimension rather than CF indexed ragged
  arrays (`sample_dimension` / `instance_dimension` attributes are not
  set). This is a pragmatic choice, since the flat layout is simpler to
  read and write, and all major tools handle it correctly.
- `standard_name` attributes are set on coordinate variables but not on
  all data variables (the 19 event metrics do not have CF standard
  names, as MHW metrics are domain-specific).

## Alternative output formats

The compute functions always write NetCDF. To read a product into R, or
convert it to CSV, RDS, or Parquet, use
[`hw3_export()`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md),
which auto-detects the product type and is backed by the C++ reader:

\
`# Read into R (whole, or a quick preview with n =)`\
`events`` ``<-`` `[`hw3_export`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)`(``"benguela_events.nc"``)`\
[`head`](https://rdrr.io/r/utils/head.html)`(`[`hw3_export`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)`(``"benguela_events.nc"``, n ``=`` ``20``)``)`\
\
`# Convert to a flat file (format chosen by the extension)`\
[`hw3_export`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)`(``"benguela_events.nc"``, file_out ``=`` ``"events.parquet"``)`\
[`hw3_export`](https://robwschlegel.github.io/heatwave3/reference/hw3_export.md)`(``"benguela_clim.nc"``,   file_out ``=`` ``"clim.csv"``)`

**Format comparison:**

| Format | Size | Speed | Interop | Notes |
|----|----|----|----|----|
| NetCDF | Small (compressed) | Fast (C library) | Excellent | Primary format, always produced |
| Parquet | Small (columnar) | Fast | Good (R/Python/Spark) | Requires `arrow` package |
| RDA | Medium | Fast (R native) | R only | Contains a list named `hw3_data` |
| CSV | Large (text) | Slow | Universal | Not recommended for large grids |
