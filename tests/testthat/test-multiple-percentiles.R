# Several thresholds in one climatology file, and several analyses from one
# read of the SST: both must equal separate files and separate calls.

sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
glo_file <- system.file("extdata/glorys_depth_test.nc", package = "heatwave3")
cp <- c("1982-01-01", "2011-12-31")
cp_glo <- c("1993-01-01", "2019-12-31")
pct <- c(90, 10, 99.5)

sorted <- function(f) {
  ev <- hw3_export(f)
  ev <- ev[do.call(order, ev[c("lon", "lat", if (!is.null(ev$depth)) "depth", "event_no")]), ]
  rownames(ev) <- NULL
  ev
}
attrs <- function(f, var = 0) {
  nc <- ncdf4::nc_open(f)
  on.exit(ncdf4::nc_close(nc))
  ncdf4::ncatt_get(nc, var)
}
expect_same_products <- function(a, b) {
  expect_identical(names(a), names(b))
  for (n in names(a)) {
    expect_identical(if (n == "events") sorted(a[[n]]) else hw3_export(a[[n]]),
                     if (n == "events") sorted(b[[n]]) else hw3_export(b[[n]]))
  }
}

# One combined file, and the same climatologies in separate files
make_clims <- function(file, period, ...) {
  stem <- tempfile()
  list(one = ts2clm3(file, stem, period, pctile = pct, quiet = TRUE, ...),
       sep = ts2clm3(file, paste0(stem, "_", pct), period, pctile = pct, quiet = TRUE, ...))
}

test_that("one file holds the thresholds of separate files", {
  skip_if(sst_file == "" || glo_file == "", "test data not available")
  check <- function(...) {
    cl <- make_clims(...)
    expect_length(cl$one, 1)
    all <- hw3_export(cl$one)
    for (i in seq_along(pct)) {
      sep <- hw3_export(cl$sep[i])
      v <- paste0("thresh_p", pct[i])
      expect_identical(all[[v]], sep$thresh)
      expect_identical(all$seas, sep$seas)
      expect_identical(hw3_read_clim_nc(cl$one, pct[i]), hw3_read_clim_nc(cl$sep[i]))
      expect_equal(attrs(cl$one, v)$pctile, pct[i])
    }
    expect_identical(setdiff(names(all), "depth"),
                     c("lon", "lat", "doy", "seas", paste0("thresh_p", pct)))
    expect_equal(attrs(cl$one)$pctile, pct)
    # the hyperslab reader and the chunked export hold the same columns
    expect_true(all(names(all) %in% names(hw3_export(cl$one, n = 5))))
    expect_identical(hw3_export(cl$one, vars = "thresh_p10")$thresh_p10, all$thresh_p10)
    csv <- tempfile(fileext = ".csv")
    hw3_export(cl$one, csv, chunk_size = 400)
    expect_equal(utils::read.csv(csv), all)
  }
  check(sst_file, cp)
  check(sst_file, cp, var = TRUE, roundClm = FALSE, n_threads = 2)
  check(glo_file, cp_glo, depth_range = c(0, 10))
})

test_that("a single percentile is stored as before", {
  skip_if(sst_file == "", "sst_test.nc not available")
  f <- ts2clm3(sst_file, tempfile(), cp, quiet = TRUE)
  expect_named(hw3_export(f), c("lon", "lat", "doy", "seas", "thresh"))
  expect_equal(attrs(f)$pctile, 90)
  # its percentile may be given, but must be the right one
  stem <- tempfile()
  a <- detect_event3(sst_file, stem, f, quiet = TRUE, pctile = 90)
  expect_identical(attrs(a[["events"]])$pctile, 90)
  expect_error(detect_event3(sst_file, stem, f, quiet = TRUE, pctile = 95),
               "no threshold for pctile = 95 \\(available: 90\\)")
})

test_that("a threshold must be chosen from a file that holds several", {
  skip_if(sst_file == "", "sst_test.nc not available")
  cl <- make_clims(sst_file, cp)$one
  msg <- "several thresholds \\(pctile = 90, 10, 99.5\\): choose one with 'pctile'"
  expect_error(detect_event3(sst_file, tempfile(), cl, quiet = TRUE), msg)
  expect_error(detect_blob3(sst_file, cl), msg)
  expect_error(event_line3(sst_file, cl, 26.525, -34.125), msg)
  expect_error(detect_event3(sst_file, tempfile(), cl, quiet = TRUE, pctile = 95),
               "no threshold for pctile = 95")
})

test_that("functions use the threshold they are given", {
  skip_if(sst_file == "", "sst_test.nc not available")
  cl <- make_clims(sst_file, cp)
  expect_identical(detect_blob3(sst_file, cl$one, coldSpells = TRUE, pctile = 10),
                   detect_blob3(sst_file, cl$sep[2], coldSpells = TRUE))
  skip_if_not_installed("ggplot2")
  line <- function(...) {
    event_line3(sst_file, lon = 26.525, lat = -34.125, start_date = "2010-01-01",
                end_date = "2010-12-31", ...)$data
  }
  expect_identical(line(clim_file = cl$one, pctile = 10), line(clim_file = cl$sep[2]))
})

test_that("categories use the threshold the events were detected with", {
  skip_if(sst_file == "", "sst_test.nc not available")
  cl <- make_clims(sst_file, cp)
  for (i in 1:2) {
    cold <- pct[i] == 10
    ev <- detect_event3(sst_file, tempfile(), cl$sep[i], coldSpells = cold,
                        quiet = TRUE, n_threads = 1)[["events"]]
    expect_identical(category3(ev, cl$one, sst_file = sst_file),
                     category3(ev, cl$sep[i], sst_file = sst_file))
    daily <- function(f) category_daily3(sst_file, f, ev, c("2010-01-01", "2010-12-31"),
                                         coldSpells = cold)
    expect_identical(daily(cl$one), daily(cl$sep[i]))
  }
})

test_that("several analyses from one read equal separate calls", {
  skip_if(sst_file == "" || glo_file == "", "test data not available")
  check <- function(file, clims, ...) {
    stem <- tempfile()
    cold <- c(FALSE, TRUE, FALSE)
    multi <- detect_event3(file, paste0(stem, 1:3), clims$one, pctile = pct,
                           coldSpells = cold, quiet = TRUE, ...)
    expect_length(multi, 3)
    for (i in 1:3) {
      expect_same_products(multi[[i]],
                           detect_event3(file, paste0(stem, "s", i), clims$sep[i],
                                         coldSpells = cold[i], quiet = TRUE, ...))
      if ("events" %in% names(multi[[i]])) {
        expect_equal(attrs(multi[[i]][["events"]])$pctile, pct[i])
        expect_equal(attrs(multi[[i]][["events"]])$coldSpells, as.integer(cold[i]))
      }
    }
    # one climatology file for each analysis
    sep <- detect_event3(file, paste0(stem, "v", 1:3), clims$sep, coldSpells = cold,
                         quiet = TRUE, ...)
    for (i in 1:3) expect_same_products(sep[[i]], multi[[i]])
  }
  cl <- make_clims(sst_file, cp)
  check(sst_file, cl, category = TRUE, daily = "also")
  check(sst_file, cl, protoEvent = TRUE, time_range = c("2000-01-01", "2010-12-31"),
        lon_range = c(26.5, 26.6))
  check(glo_file, make_clims(glo_file, cp_glo, depth_range = c(0, 10)), category = TRUE)
})

test_that("detect3 equals ts2clm3 then detect_event3", {
  glo_dir <- system.file("extdata/glorys_depth_test_annual", package = "heatwave3")
  skip_if(sst_file == "" || glo_file == "" || glo_dir == "", "test data not available")
  check <- function(file, period, clim = list(), ev = list()) {
    stem <- tempfile()
    cold <- c(FALSE, TRUE, FALSE)
    nm <- paste0(stem, 1:3)
    out <- do.call(detect3, c(list(file, nm, period, pctile = pct, coldSpells = cold,
                                   quiet = TRUE), clim, ev))
    one <- do.call(detect3, c(list(file, paste0(stem, "one"), period, pctile = 10,
                                   coldSpells = TRUE, quiet = TRUE), clim, ev))
    expect_same_products(one, out[[2]])
    for (i in 1:3) {
      s <- paste0(stem, "s", i)
      f <- do.call(ts2clm3, c(list(file, s, period, pctile = pct[i], quiet = TRUE), clim))
      w <- do.call(detect_event3, c(list(file, s, coldSpells = cold[i], quiet = TRUE),
                                    clim[intersect(names(clim), "time_range")], ev))
      expect_same_products(out[[i]], c(clim = f, w))
      expect_identical(attrs(out[[i]][["clim"]]), attrs(f))
    }
  }
  check(sst_file, cp, ev = list(category = TRUE, daily = "also"))
  check(sst_file, cp, clim = list(time_range = c("1982-01-01", "2015-12-31"),
                                  lat_range = c(-34.2, -34), maxPadLength = 3))
  check(glo_file, cp_glo, clim = list(depth_range = c(0, 10)), ev = list(minDuration = 4))
  check(glo_file, cp_glo, clim = list(depth = 1))
  check(glo_dir, cp_glo, ev = list(daily = "only", slim = TRUE))
})

test_that("inconsistent analyses are refused", {
  skip_if(sst_file == "" || glo_file == "", "test data not available")
  cl <- make_clims(sst_file, cp)
  stem <- tempfile()
  nm <- paste0(stem, 1:2)
  expect_error(detect_event3(sst_file, c(stem, stem), cl$one, pctile = c(90, 10)),
               "its own 'name'")
  expect_error(detect_event3(sst_file, nm, cl$one, pctile = pct), "one 'pctile' for all")
  expect_error(detect_event3(sst_file, nm, cl$sep), "one 'clim_file' for all")
  glo <- ts2clm3(glo_file, tempfile(), cp_glo, quiet = TRUE)
  expect_error(detect_event3(sst_file, nm, c(cl$sep[1], glo), quiet = TRUE), "share a grid")
})
