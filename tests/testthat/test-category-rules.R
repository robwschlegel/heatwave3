# The category rules that differ from heatwaveR (issue #32,
# vignettes/articles/category-rules.Rmd).
# Every case is run as heatwaves and, mirrored around 20, as cold-spells.

daily_cat <- function(temp, seas, thresh, cold, ...) {
  n <- length(temp)
  flip <- function(x) if (cold) 40 - x else x
  r <- detect_event_array3(flip(temp), rep_len(flip(seas), n), rep_len(flip(thresh), n),
                           coldSpells = cold, ...)
  expect_true(all(r$event))
  as.integer(r$category)
}

test_that("a threshold on the wrong side of seas, or equal to it, gives no category", {
  x <- c(20.2, 21.1, 21.6, 22.1, 20.2)
  for (cold in c(FALSE, TRUE)) {
    expect_identical(daily_cat(x, 20, 19.5, cold), rep(0L, 5))
    expect_identical(daily_cat(x, 20, 20, cold), rep(0L, 5))
    # only the days concerned lose theirs
    expect_identical(daily_cat(rep(21.5, 6), 20, c(21, 19.5, 21, 20, 21, 21), cold),
                     c(1L, 0L, 1L, 0L, 1L, 1L))
  }
})

test_that("a day on a higher limit has the higher category, one on the threshold none", {
  for (cold in c(FALSE, TRUE)) {
    expect_identical(daily_cat(c(21.5, 22, 22.5, 23, 24), 20, 21, cold), c(1L, 2L, 2L, 3L, 4L))
    # day 6 is a gap day exactly on the threshold
    expect_identical(daily_cat(c(rep(21.5, 5), 21, rep(21.5, 5)), 20, 21, cold),
                     c(rep(1L, 5), 0L, rep(1L, 5)))
  }
})

test_that("roundVal sets the decimals of the category limits", {
  # interval 0.04: 0 to one decimal, so undefined
  expect_identical(daily_cat(rep(20.05, 5), 20, 20.04, FALSE), rep(1L, 5))
  expect_identical(daily_cat(rep(20.05, 5), 20, 20.04, FALSE, roundVal = 1), rep(0L, 5))
})

# Three pixels x 40 days; days 11 to 20 are an event in each. Pixel 1 has a
# valid threshold; in pixel 2 days 17 to 20 are reversed; pixel 3 is reversed
# throughout and its anomalies have the opposite sign of the event.
write_case <- function(cold) {
  flip <- function(x) if (cold) 40 - x else x
  days <- 11:20
  temp <- matrix(19, 3, 40)
  temp[1:2, days] <- 21.5
  temp[3, days] <- 19.95
  thresh <- matrix(21, 3, 366)
  thresh[2, 17:20] <- 19.9
  thresh[3, ] <- 19.9
  stem <- tempfile()
  lon <- ncdf4::ncdim_def("lon", "degrees_east", 1:3)
  lat <- ncdf4::ncdim_def("lat", "degrees_north", 1)
  # stored as [lon, lat, last]: ncdf4 lists the dimensions in reverse
  write <- function(file, last, vars) {
    v <- lapply(names(vars), function(n)
      ncdf4::ncvar_def(n, "degC", list(last, lat, lon), missval = -999, prec = "double"))
    nc <- ncdf4::nc_create(file, v)
    for (i in seq_along(v)) ncdf4::ncvar_put(nc, v[[i]], t(flip(vars[[i]])))
    ncdf4::nc_close(nc)
  }
  time <- as.integer(as.Date("2001-01-01")) + 0:39
  write(paste0(stem, "_sst.nc"), ncdf4::ncdim_def("time", "days since 1970-01-01", time),
        list(sst = temp))
  write(paste0(stem, "_clim.nc"), ncdf4::ncdim_def("doy", "", 1:366),
        list(seas = matrix(20, 3, 366), thresh = thresh))
  stem
}

for (cold in c(FALSE, TRUE)) test_that(paste("undefined days count as gap days, coldSpells =", cold), {
  skip_if_not_installed("ncdf4")
  stem <- write_case(cold)
  sst <- paste0(stem, "_sst.nc")
  clim <- paste0(stem, "_clim.nc")
  with_cat <- paste0(stem, "_with")
  without <- paste0(stem, "_without")
  detect_event3(sst, with_cat, clim, coldSpells = cold, category = TRUE, daily = "also",
                quiet = TRUE)
  detect_event3(sst, without, clim, coldSpells = cold, quiet = TRUE)

  inline <- category3(paste0(with_cat, "_events.nc"))
  inline <- inline[order(inline$lon), ]
  expect_identical(inline$duration, rep(10L, 3))
  expect_identical(inline$category, c("I Moderate", "I Moderate", NA))
  expect_equal(inline$p_moderate, c(100, 60, NA))
  expect_equal(inline$p_extreme, c(0, 0, NA))

  # Computed afterwards: pixel 3's intensity has the opposite sign, which must
  # not change the direction of the others
  ev <- hw3_export(paste0(without, "_events.nc"))
  expect_true(any(ev$intensity_max > 0) && any(ev$intensity_max < 0))
  after <- category3(paste0(without, "_events.nc"), clim, sst_file = sst)
  expect_equal(after[order(after$lon), ], inline, ignore_attr = "row.names")
  expect_error(category3(paste0(without, "_events.nc"), clim, sst_file = sst,
                         coldSpells = !cold), "contradicts coldSpells")

  d <- hw3_export(paste0(with_cat, "_events_daily.nc"))
  d <- d[d$event, ]
  expect_equal(as.vector(table(factor(d$lon, 1:3), is.na(d$category))[, "FALSE"]), c(10, 6, 0))
  win <- category_daily3(sst, clim, paste0(with_cat, "_events.nc"),
                         c("2001-01-11", "2001-01-20"), coldSpells = cold, ice_thresh = -99)
  key <- function(x) x[order(x$lon, x$t), "category"]
  expect_identical(key(win), key(d))
  # The direction comes from the events file, whatever coldSpells says
  for (cs in list(NULL, !cold)) {
    expect_identical(category_daily3(sst, clim, paste0(with_cat, "_events.nc"),
                                     c("2001-01-11", "2001-01-20"), coldSpells = cs,
                                     ice_thresh = -99), win)
  }
  if (cold) {
    ice <- category_daily3(sst, clim, paste0(with_cat, "_events.nc"),
                           c("2001-01-11", "2001-01-20"), coldSpells = TRUE, ice_thresh = 99)
    expect_true(all(ice$category == 5L))
  }
})

test_that("a file whose events all lack a category is not mistaken for one without categories", {
  skip_if_not_installed("ncdf4")
  stem <- write_case(FALSE)
  detect_event3(paste0(stem, "_sst.nc"), stem, category = TRUE, lon_range = c(2.9, 3.1), quiet = TRUE)
  cats <- category3(paste0(stem, "_events.nc"))
  expect_identical(cats$category, NA_character_)
  expect_true("category" %in% names(hw3_export(paste0(stem, "_events.nc"))))
})
