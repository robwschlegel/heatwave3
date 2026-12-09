# Inputs and products are read whatever their storage type: packed integers
# (scale_factor / add_offset / _FillValue) are decoded by every reader.

sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
cp <- c("1982-01-01", "2011-12-31")

# Copies `src` to `dst`, storing `pack` variables as int32 with the given
# scale_factor (and add_offset), NA as the integer _FillValue. Everything else,
# attributes included, is copied unchanged.
pack_copy <- function(src, dst, pack, scale, offset = 0) {
  fill <- -2147483647L
  a <- ncdf4::nc_open(src)
  on.exit(ncdf4::nc_close(a))
  defs <- lapply(a$var, function(v) {
    p <- v$name %in% pack
    prec <- if (p || v$prec == "int") "integer" else v$prec
    real <- prec %in% c("float", "double")
    mv <- if (p) fill else if (!real && is.na(v$missval)) NULL else v$missval
    ncdf4::ncvar_def(v$name, v$units, v$dim, missval = mv, prec = prec,
                     longname = v$longname, compression = 1)
  })
  b <- ncdf4::nc_create(dst, defs, force_v4 = TRUE)
  for (v in a$var) {
    p <- v$name %in% pack
    # Packed variables from their decoded values, the rest as stored
    x <- ncdf4::ncvar_get(a, v$name, raw_datavals = !p, collapse_degen = FALSE)
    if (p) x <- as.integer(round((x - offset) / scale))
    ncdf4::ncvar_put(b, v$name, x)
    for (at in names(ncdf4::ncatt_get(a, v$name))) {
      if (at %in% c("_FillValue", "units", "long_name")) next
      ncdf4::ncatt_put(b, v$name, at, ncdf4::ncatt_get(a, v$name, at)$value)
    }
    if (v$name %in% pack) {
      ncdf4::ncatt_put(b, v$name, "scale_factor", scale, prec = "double")
      if (offset != 0) ncdf4::ncatt_put(b, v$name, "add_offset", offset, prec = "double")
    }
  }
  for (dn in names(a$dim)) {
    if (!a$dim[[dn]]$create_dimvar) next  # e.g. the event table's `event`
    for (at in names(ncdf4::ncatt_get(a, dn))) {
      if (at %in% c("units", "_FillValue")) next
      ncdf4::ncatt_put(b, dn, at, ncdf4::ncatt_get(a, dn, at)$value)
    }
  }
  g <- ncdf4::ncatt_get(a, 0)
  for (at in names(g)) ncdf4::ncatt_put(b, 0, at, g[[at]])
  ncdf4::nc_close(b)
  invisible(dst)
}

sorted <- function(e) {
  e <- e[order(e$lon, e$lat, e$event_no), ]
  rownames(e) <- NULL
  e
}

test_that("SST packed as int32 is decoded like the same values packed as int16", {
  skip_if(sst_file == "", "sst_test.nc not available")
  skip_if_not_installed("ncdf4")
  # The fixture is int16 with scale_factor 0.01 and add_offset 273.15; the
  # same raw values and attributes, stored as int32
  nc <- ncdf4::nc_open(sst_file)
  sc <- ncdf4::ncatt_get(nc, "analysed_sst", "scale_factor")$value
  of <- ncdf4::ncatt_get(nc, "analysed_sst", "add_offset")$value
  ncdf4::nc_close(nc)
  sst32 <- pack_copy(sst_file, tempfile(fileext = ".nc"), "analysed_sst", sc, of)
  nc <- ncdf4::nc_open(sst32)
  expect_equal(nc$var$analysed_sst$prec, "int")
  ncdf4::nc_close(nc)

  a <- tempfile(); b <- tempfile()
  detect3(sst_file, a, climatologyPeriod = cp, category = TRUE, quiet = TRUE)
  detect3(sst32, b, climatologyPeriod = cp, category = TRUE, quiet = TRUE)
  expect_identical(hw3_export(paste0(b, "_clim.nc")), hw3_export(paste0(a, "_clim.nc")))
  expect_identical(sorted(hw3_export(paste0(b, "_events.nc"))),
                   sorted(hw3_export(paste0(a, "_events.nc"))))
})

test_that("products packed as int32 (scale_factor 1e-4) read back exactly", {
  skip_if(sst_file == "", "sst_test.nc not available")
  skip_if_not_installed("ncdf4")
  stem <- tempfile()
  ts2clm3(sst_file, stem, climatologyPeriod = cp, var = TRUE, quiet = TRUE)
  clim <- paste0(stem, "_clim.nc")
  detect_event3(sst_file, stem, category = TRUE, quiet = TRUE)
  detect_event3(sst_file, paste0(stem, "_d"), clim_file = clim, daily = "only",
                quiet = TRUE)
  events <- paste0(stem, "_events.nc")
  daily <- paste0(stem, "_d_events_daily.nc")

  clim_p <- pack_copy(clim, tempfile(fileext = ".nc"), c("seas", "thresh", "var"), 1e-4)
  metrics <- c("intensity_mean", "intensity_max", "intensity_var", "intensity_cumulative",
               "intensity_mean_relThresh", "intensity_max_relThresh",
               "intensity_var_relThresh", "intensity_cumulative_relThresh",
               "intensity_mean_abs", "intensity_max_abs", "intensity_var_abs",
               "intensity_cumulative_abs", "rate_onset", "rate_decline",
               "p_moderate", "p_strong", "p_severe", "p_extreme")
  events_p <- pack_copy(events, tempfile(fileext = ".nc"), metrics, 1e-4)
  daily_p <- pack_copy(daily, tempfile(fileext = ".nc"),
                       c("temp", "seas", "thresh", "intensity"), 1e-4)

  # Decoded by division, so every value equals the unpacked one exactly
  expect_identical(hw3_export(clim_p), hw3_export(clim))
  expect_identical(hw3_export(events_p), hw3_export(events))
  expect_identical(category3(events_p), category3(events))
  expect_identical(block_average3(events_p), block_average3(events))

  # The per-day file holds float32 values, so packing to 4 decimals rounds
  # them: compare with the unpacked values rounded the same way
  d <- hw3_export(daily); dp <- hw3_export(daily_p)
  for (v in c("temp", "seas", "thresh", "intensity")) {
    expect_identical(dp[[v]], round(d[[v]], 4), label = v)
  }
  expect_identical(dp$event, d$event)

  # Detection from a packed climatology equals detection from the original
  a <- tempfile(); b <- tempfile()
  detect_event3(sst_file, a, clim_file = clim, category = TRUE, quiet = TRUE)
  detect_event3(sst_file, b, clim_file = clim_p, category = TRUE, quiet = TRUE)
  expect_identical(sorted(hw3_export(paste0(b, "_events.nc"))),
                   sorted(hw3_export(paste0(a, "_events.nc"))))
})

# Storage type and scale_factor of each variable of a NetCDF file
storage <- function(file) {
  nc <- ncdf4::nc_open(file)
  on.exit(ncdf4::nc_close(nc))
  t(sapply(nc$var, function(v) {
    sc <- ncdf4::ncatt_get(nc, v$name, "scale_factor")
    c(prec = v$prec, scale = if (sc$hasatt) format(sc$value) else NA)
  }))
}

test_that("the climatology and event metrics are stored as packed int32", {
  skip_if(sst_file == "", "sst_test.nc not available")
  skip_if_not_installed("ncdf4")
  stem <- tempfile()
  ts2clm3(sst_file, stem, climatologyPeriod = cp, var = TRUE, quiet = TRUE)
  detect_event3(sst_file, stem, category = TRUE, quiet = TRUE)

  s <- storage(paste0(stem, "_clim.nc"))
  for (v in c("seas", "thresh", "var")) {
    expect_equal(s[v, "prec"], "int", label = v)
    expect_equal(s[v, "scale"], "1e-04", label = v)  # roundClm = 4
  }
  s <- storage(paste0(stem, "_events.nc"))
  expect_equal(unname(s[c("lon", "lat"), "prec"]), c("double", "double"))
  real <- c("intensity_mean", "intensity_max", "intensity_var", "intensity_cumulative",
            "intensity_mean_relThresh", "intensity_max_relThresh",
            "intensity_var_relThresh", "intensity_cumulative_relThresh",
            "intensity_mean_abs", "intensity_max_abs", "intensity_var_abs",
            "intensity_cumulative_abs", "rate_onset", "rate_decline")
  for (v in real) {
    expect_equal(s[v, "prec"], "int", label = v)
    # roundRes = 4; the fewest decimals that hold every value exactly, so 2
    # for maximum and sum of the fixture's temperatures (0.01 K steps)
    two <- v %in% c("intensity_max_abs", "intensity_cumulative_abs")
    expect_equal(s[v, "scale"], if (two) "0.01" else "1e-04", label = v)
  }
  # Whole percentages need no decimals
  for (v in c("p_moderate", "p_strong", "p_severe", "p_extreme")) {
    expect_equal(s[v, "prec"], "int", label = v)
    expect_equal(s[v, "scale"], "1", label = v)
  }
})

test_that("packing follows the rounding, and unrounded values stay double", {
  skip_if(sst_file == "", "sst_test.nc not available")
  skip_if_not_installed("ncdf4")
  r2 <- tempfile(); r0 <- tempfile()
  ts2clm3(sst_file, r2, climatologyPeriod = cp, roundClm = 2, quiet = TRUE)
  ts2clm3(sst_file, r0, climatologyPeriod = cp, roundClm = FALSE, quiet = TRUE)
  expect_equal(storage(paste0(r2, "_clim.nc"))["thresh", "scale"], "0.01")
  expect_equal(storage(paste0(r0, "_clim.nc"))["thresh", "prec"], "double")
  c2 <- hw3_export(paste0(r2, "_clim.nc"))
  c0 <- hw3_export(paste0(r0, "_clim.nc"))
  expect_identical(c2$thresh, round(c2$thresh, 2))
  expect_false(identical(c0$thresh, round(c0$thresh, 4)))
})

test_that("an event metric beyond the int32 range is stored as double", {
  skip_if_not_installed("ncdf4")
  # One pixel in kelvin, +3 K from 2002: a single event of ~2900 days whose
  # cumulative absolute intensity (~850,000 K days) cannot be packed with 4
  # decimals (int32 holds +-214,748.3647)
  set.seed(42)
  t <- seq(as.Date("1990-01-01"), as.Date("2009-12-31"), by = "day")
  temp <- 290 + 2 * sin(2 * pi * as.numeric(format(t, "%j")) / 365.25) +
    rnorm(length(t), sd = 0.3) + ifelse(t >= as.Date("2002-01-01"), 3, 0)
  f <- tempfile(fileext = ".nc")
  dims <- list(ncdf4::ncdim_def("lon", "degrees_east", 10),
               ncdf4::ncdim_def("lat", "degrees_north", 40),
               ncdf4::ncdim_def("time", "days since 1990-01-01", as.numeric(t - t[1])))
  nc <- ncdf4::nc_create(f, ncdf4::ncvar_def("sst", "K", dims, prec = "double"))
  ncdf4::ncvar_put(nc, "sst", temp)
  ncdf4::nc_close(nc)

  stem <- tempfile()
  detect3(f, stem, climatologyPeriod = c("1990-01-01", "1999-12-31"), quiet = TRUE)
  s <- storage(paste0(stem, "_events.nc"))
  expect_equal(s["intensity_cumulative_abs", "prec"], "double")
  expect_equal(s["intensity_cumulative", "prec"], "int")
  expect_equal(s["intensity_max_abs", "prec"], "int")

  ev <- hw3_export(paste0(stem, "_events.nc"))
  long <- ev[which.max(ev$duration), ]
  expect_gt(long$duration, 2500)
  in_event <- t >= long$date_start & t <= long$date_end
  expect_equal(long$intensity_cumulative_abs, round(sum(temp[in_event]), 4))
})
