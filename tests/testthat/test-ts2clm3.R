# Tests for ts2clm3 — name-stem output, console summary, and heatwaveR parity

test_that("ts2clm3 matches heatwaveR::ts2clm for a single pixel", {
  skip_if_not(file.exists("/Volumes/OceanData/OSTIA_East_Coast_MHW/SWIO_Jan1982-Dec2021.nc"),
              "SWIO test data not available")

  sst_file <- "/Volumes/OceanData/OSTIA_East_Coast_MHW/SWIO_Jan1982-Dec2021.nc"
  stem <- tempfile()
  clim_file <- paste0(stem, "_clim.nc")
  on.exit(unlink(clim_file))

  ts2clm3(file_in = sst_file, name = stem,
          climatologyPeriod = c("1982-01-01", "2011-12-31"),
          lon_range = c(25.025, 25.075),
          lat_range = c(-33.975, -33.925),
          var_name = "analysed_sst", quiet = TRUE)

  expect_true(file.exists(clim_file))

  nc <- ncdf4::nc_open(clim_file)
  seas_hw3 <- ncdf4::ncvar_get(nc, "seas")
  thresh_hw3 <- ncdf4::ncvar_get(nc, "thresh")
  hw3_lon <- ncdf4::ncvar_get(nc, "lon")
  hw3_lat <- ncdf4::ncvar_get(nc, "lat")
  ncdf4::nc_close(nc)

  nc2 <- ncdf4::nc_open(sst_file)
  lon <- ncdf4::ncvar_get(nc2, "longitude")
  lat <- ncdf4::ncvar_get(nc2, "latitude")
  time_raw <- ncdf4::ncvar_get(nc2, "time")
  li <- which.min(abs(lon - hw3_lon[1]))
  lj <- which.min(abs(lat - hw3_lat[1]))
  sst <- ncdf4::ncvar_get(nc2, "analysed_sst", start = c(li, lj, 1), count = c(1, 1, -1))
  ncdf4::nc_close(nc2)

  dates <- as.Date("1981-01-01") + time_raw / 86400
  clim_r <- heatwaveR::ts2clm(data.frame(t = dates, temp = as.numeric(sst)),
                               climatologyPeriod = c("1982-01-01", "2011-12-31"),
                               clmOnly = TRUE)

  hw3_seas_px <- seas_hw3[, 1, 1]
  hw3_thresh_px <- thresh_hw3[, 1, 1]

  expect_equal(length(hw3_seas_px), 366)
  expect_equal(max(abs(hw3_seas_px - clim_r$seas)), 1e-04, tolerance = 1e-04)
  expect_equal(max(abs(hw3_thresh_px - clim_r$thresh)), 0, tolerance = 1e-04)
})

test_that("ts2clm3 input validation works", {
  expect_error(ts2clm3(), "file_in and name")
  expect_error(ts2clm3("nonexistent.nc", tempfile(), c("1982-01-01", "2011-12-31")),
               "does not exist")
  expect_error(ts2clm3("in.nc", tempfile(), "1982-01-01"),
               "length 2")
})

test_that("ts2clm3 writes <name>_clim.nc and is readable via hw3_export", {
  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  skip_if(sst_file == "", "sst_test.nc not available")

  stem <- tempfile()
  out <- ts2clm3(sst_file, name = stem,
                 climatologyPeriod = c("1982-01-01", "2011-12-31"), quiet = TRUE)

  expect_equal(out, paste0(stem, "_clim.nc"))
  expect_true(file.exists(out))

  clim_df <- hw3_export(out)
  expect_s3_class(clim_df, "data.frame")
  expect_named(clim_df, c("lon", "lat", "doy", "seas", "thresh"))
  expect_equal(nrow(clim_df), 2 * 3 * 366)

  # auto-detected product
  expect_equal(hw3_file_meta(out)$product, "climatology")

  # CSV export round-trips
  csv_file <- tempfile(fileext = ".csv")
  hw3_export(out, file_out = csv_file)
  expect_equal(utils::read.csv(csv_file), clim_df, ignore_attr = TRUE)

  # portion read
  expect_equal(nrow(hw3_export(out, n = 10)), 10)
})

test_that("ts2clm3 prints a console summary unless quiet", {
  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  skip_if(sst_file == "", "sst_test.nc not available")

  stem <- tempfile()
  out <- utils::capture.output(
    ts2clm3(sst_file, name = stem, climatologyPeriod = c("1982-01-01", "2011-12-31"))
  )
  joined <- paste(out, collapse = "\n")
  expect_match(joined, "Climatology written to")
  expect_match(joined, "hw3_export")

  # quiet suppresses the summary block
  stem2 <- tempfile()
  out2 <- utils::capture.output(
    ts2clm3(sst_file, name = stem2, climatologyPeriod = c("1982-01-01", "2011-12-31"),
            quiet = TRUE)
  )
  expect_false(any(grepl("Climatology written to", out2)))
})

test_that("hw3_export writes chunked climatology parquet", {
  skip_if_not_installed("arrow")

  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  skip_if(sst_file == "", "sst_test.nc not available")

  stem <- tempfile()
  ts2clm3(sst_file, name = stem,
          climatologyPeriod = c("1982-01-01", "2011-12-31"), quiet = TRUE)
  clim_file <- paste0(stem, "_clim.nc")

  parquet_file <- tempfile(fileext = ".parquet")
  hw3_export(clim_file, parquet_file, chunk_size = 100L)
  pq_df <- as.data.frame(arrow::read_parquet(parquet_file))

  expect_equal(pq_df, hw3_export(clim_file), ignore_attr = TRUE)
})

test_that("multi-file readers fail fast unless skipping is explicit", {
  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  skip_if(sst_file == "", "sst_test.nc not available")

  missing_file <- file.path(tempdir(), "missing_hw3_file.nc")

  expect_error(
    ts2clm3(file_in = c(sst_file, missing_file), name = tempfile(),
            climatologyPeriod = c("1982-01-01", "2011-12-31"), quiet = TRUE),
    "No such file|open"
  )

  expect_no_error(
    ts2clm3(file_in = c(missing_file, sst_file), name = tempfile(),
            climatologyPeriod = c("1982-01-01", "2011-12-31"),
            skip_bad_files = TRUE, quiet = TRUE)
  )
})

test_that("ts2clm3 preserves input temperature units in climatology output", {
  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  skip_if(sst_file == "", "sst_test.nc not available")

  stem <- tempfile()
  ts2clm3(sst_file, name = stem,
          climatologyPeriod = c("1982-01-01", "2011-12-31"), quiet = TRUE)

  nc <- ncdf4::nc_open(paste0(stem, "_clim.nc"))
  on.exit(ncdf4::nc_close(nc), add = TRUE)
  expect_equal(ncdf4::ncatt_get(nc, "seas", "units")$value, "kelvin")
  expect_equal(ncdf4::ncatt_get(nc, "thresh", "units")$value, "kelvin")
})

test_that("ts2clm3 writes the exact climatology long names", {
  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  skip_if(sst_file == "", "sst_test.nc not available")

  stem <- tempfile()
  ts2clm3(sst_file, name = stem, var = TRUE,
          climatologyPeriod = c("1982-01-01", "2011-12-31"), quiet = TRUE)

  nc <- ncdf4::nc_open(paste0(stem, "_clim.nc"))
  on.exit(ncdf4::nc_close(nc), add = TRUE)
  expect_identical(ncdf4::ncatt_get(nc, "seas", "long_name")$value, "seasonal climatology")
  expect_identical(ncdf4::ncatt_get(nc, "thresh", "long_name")$value, "threshold climatology")
  expect_identical(ncdf4::ncatt_get(nc, "var", "long_name")$value, "variance climatology")
})

test_that("ts2clm3 rejects unsupported CF calendars explicitly", {
  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  skip_if(sst_file == "", "sst_test.nc not available")

  sst_copy <- tempfile(fileext = ".nc")
  file.copy(sst_file, sst_copy)

  nc <- ncdf4::nc_open(sst_copy, write = TRUE)
  ncdf4::ncatt_put(nc, "time", "calendar", "noleap")
  ncdf4::nc_close(nc)

  expect_error(
    ts2clm3(file_in = sst_copy, name = tempfile(),
            climatologyPeriod = c("1982-01-01", "2011-12-31"), quiet = TRUE),
    "Unsupported CF calendar"
  )
})

test_that("each day's window holds its real neighbouring days, within the climatology period", {
  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  skip_if(sst_file == "", "sst_test.nc not available")
  px <- list(lon_range = c(26.52, 26.53), lat_range = c(-34.13, -34.12))

  out <- do.call(ts2clm3, c(list(sst_file, name = tempfile(),
                                 climatologyPeriod = c("1982-01-01", "2011-12-31"),
                                 smoothPercentile = FALSE, roundClm = FALSE, quiet = TRUE), px))
  clim <- hw3_export(out)
  expect_equal(nrow(clim), 366)

  g <- do.call(hw3_read_sst, c(list(sst_file, "analysed_sst"), px))
  t <- as.Date(g$time_days - 2440588L, origin = "1970-01-01")
  keep <- t >= as.Date("1982-01-01") & t <= as.Date("2011-12-31")
  x <- g$sst[keep]; t <- t[keep]
  # 366 days per year, as heatwaveR spreads them: 29 February of a common year
  # is the mean of 28 February and 1 March, rounded to 2 decimals
  series <- unlist(lapply(1982:2011, function(y) {
    v <- x[format(t, "%Y") == as.character(y)]
    if (length(v) == 365) v <- append(v, round(mean(v[59:60]), 2), after = 59)
    v
  }))
  ref <- t(sapply(1:366, function(d) {
    idx <- outer(d + 366 * (0:29), -5:5, "+")
    v <- series[idx[idx >= 1 & idx <= length(series)]]
    c(mean(v), stats::quantile(v, 0.9, type = 7, names = FALSE))
  }))
  expect_equal(clim$seas, ref[, 1], tolerance = 1e-12)
  expect_equal(clim$thresh, ref[, 2], tolerance = 1e-12)
})

test_that("several percentiles in one call equal separate calls", {
  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  glo_dir <- system.file("extdata/glorys_depth_test_annual", package = "heatwave3")
  skip_if(sst_file == "" || glo_dir == "", "test data not available")

  attrs <- function(f) {
    nc <- ncdf4::nc_open(f)
    on.exit(ncdf4::nc_close(nc))
    ncdf4::ncatt_get(nc, 0)
  }
  pct <- c(90, 10, 99.5)
  check <- function(...) {
    stem <- tempfile()
    stems <- paste0(stem, "_p", pct)
    out <- ts2clm3(..., name = stems, pctile = pct, quiet = TRUE)
    expect_equal(out, paste0(stems, "_clim.nc"))
    for (i in seq_along(pct)) {
      one <- ts2clm3(..., name = stem, pctile = pct[i], quiet = TRUE)
      expect_identical(hw3_export(out[i]), hw3_export(one))
      expect_identical(attrs(out[i]), attrs(one))
    }
    out
  }
  clims <- check(sst_file, climatologyPeriod = c("1982-01-01", "2011-12-31"), var = TRUE)
  check(sst_file, climatologyPeriod = c("1982-01-01", "2011-12-31"),
        roundClm = FALSE, smoothPercentile = FALSE, n_threads = 2)
  # A directory of files, with depth levels
  check(glo_dir, climatologyPeriod = c("1993-01-01", "2019-12-31"), depth_range = c(0, 10))

  # The thresholds differ, the seasonal climatology does not
  p90 <- hw3_export(clims[1])
  p10 <- hw3_export(clims[2])
  expect_identical(p90$seas, p10$seas)
  expect_true(all(p90$thresh > p10$thresh))
})

test_that("ts2clm3 needs one distinct name for each percentile", {
  sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
  skip_if(sst_file == "", "sst_test.nc not available")
  cp <- c("1982-01-01", "2011-12-31")
  stem <- tempfile()

  expect_error(ts2clm3(sst_file, paste0(stem, 1:2), cp, quiet = TRUE), "one for each")
  expect_error(ts2clm3(sst_file, paste0(stem, 1:2), cp, pctile = c(90, 10, 5), quiet = TRUE),
               "one for each")
  expect_error(ts2clm3(sst_file, stem, cp, pctile = c(90, 90), quiet = TRUE), "must differ")
  expect_error(ts2clm3(sst_file, c(stem, stem), cp, pctile = c(90, 10), quiet = TRUE),
               "its own 'name'")
  expect_error(ts2clm3(sst_file, c(stem, file.path(tempfile(), "x")), cp, pctile = c(90, 10),
                       quiet = TRUE), "Output directory does not exist")
  expect_error(detect3(sst_file, stem, cp, pctile = c(90, 10), quiet = TRUE),
               "one 'pctile' for each 'name'")
  expect_false(any(file.exists(paste0(stem, c("", 1:2), "_clim.nc"))))
})
