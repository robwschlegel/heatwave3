# AfrOCE local patch: daily categories where the threshold lies on the wrong
# side of the seasonal mean (or coincides with it).

daily_cat <- function(x, seas, thresh, cold) {
  n <- length(x)
  detect_event_array3(x, rep(seas, n), rep(thresh, n), coldSpells = cold)
}

test_that("a reversed threshold does not turn every crossing into Category IV", {
  # Cold: seas 20, thresh 20.5 (interval 0.5); anomalies 0.2, 1.1, 1.6, 2.1
  x <- c(19.8, 18.9, 18.4, 17.9, 19.8)
  cold <- daily_cat(x, 20, 20.5, TRUE)
  expect_true(all(cold$event == 1L))
  expect_equal(as.integer(cold$category), c(1L, 2L, 3L, 4L, 1L))
  # The mirrored warm case
  warm <- daily_cat(40 - x, 20, 19.5, FALSE)
  expect_equal(as.integer(warm$category), c(1L, 2L, 3L, 4L, 1L))
})

test_that("a joined gap day beyond a reversed threshold has no category", {
  x <- c(rep(19, 5), 20.2, rep(19, 5))
  r <- daily_cat(x, 20, 20.1, TRUE)
  expect_true(r$event[6] == 1L)
  expect_equal(as.integer(r$category[6]), 0L)
})

test_that("a zero interval has no category", {
  r <- daily_cat(rep(19, 6), 20, 20, TRUE)
  expect_true(all(r$event == 1L))
  expect_true(all(r$category == 0L))
})
