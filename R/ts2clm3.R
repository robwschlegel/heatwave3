#' Compute climatology for gridded NetCDF data
#'
#' Calculates seasonal and threshold climatologies for each pixel in a gridded
#' NetCDF file, following the Hobday et al. (2016) methodology. This is the
#' gridded equivalent of \code{heatwaveR::ts2clm()}.
#'
#' @param file_in Path to a single multi-timestep NetCDF file, **or** a character
#'   vector of daily NetCDF file paths, **or** a directory path containing daily
#'   NetCDF files (matched by \code{.nc} or \code{.nc4} extension).
#' @param name Output base name (a path stem). The climatology is written to
#'   \code{paste0(name, "_clim.nc")}, so \code{name = "results/cape_coast"}
#'   produces \code{results/cape_coast_clim.nc}. The directory must exist. For
#'   several percentiles (see \code{pctile}), one name puts them all in one
#'   file, and a vector with one name per percentile gives each its own file.
#' @param climatologyPeriod A character vector of length 2 specifying the start and
#'   end dates of the baseline period, for example \code{c("1982-01-01", "2011-12-31")}.
#' @param lon_range Optional numeric vector of length 2: \code{c(min_lon, max_lon)}.
#'   If \code{NULL}, all longitudes are used.
#' @param lat_range Optional numeric vector of length 2: \code{c(min_lat, max_lat)}.
#'   If \code{NULL}, all latitudes are used.
#' @param time_range Optional character vector of length 2: \code{c("start", "end")}.
#'   If \code{NULL}, all time steps are read.
#' @param depth Optional integer depth/level index for 4D data. Default \code{NULL}
#'   (no depth subsetting). Selects and squeezes a single level -- the
#'   climatology is computed as if the data were 3D. Mutually exclusive with
#'   \code{depth_range}.
#' @param depth_range Optional numeric vector of length 2:
#'   \code{c(min_depth, max_depth)} in the depth coordinate's own units
#'   (typically metres, positive down). Unlike \code{depth}, this keeps the
#'   full contiguous band of depth levels falling in this range as a real
#'   dimension: the climatology is computed independently for every
#'   \code{(lon, lat, depth)} triple, and \code{paste0(name, "_clim.nc")}
#'   gains a \code{depth} dimension/coordinate. \code{\link{detect_event3}}
#'   automatically detects and matches this depth range from the
#'   climatology file -- no separate argument is needed there. Mutually
#'   exclusive with \code{depth}. Default \code{NULL} (no depth subsetting).
#' @param var_name Name of the SST variable in the NetCDF file. If \code{NULL},
#'   the variable is auto-detected.
#' @param maxPadLength Maximum number of consecutive missing days to interpolate.
#'   Default \code{FALSE} (no interpolation). Set to an integer to enable.
#' @param windowHalfWidth Half-width of the sliding window for climatology
#'   calculation. Default \code{5} (11-day window).
#' @param pctile Percentile for the threshold climatology. Default \code{90}. May
#'   be a vector, e.g. \code{c(90, 10)} for heatwaves and cold-spells: the data
#'   are then read, and the seasonal climatology computed, only once, so several
#'   percentiles take about as long as one. With one \code{name}, the file holds
#'   one \code{seas} and a threshold for each percentile (\code{thresh_p90},
#'   \code{thresh_p10}), and \code{\link{detect_event3}} needs its
#'   \code{pctile} argument to choose one.
#' @param smoothPercentile Logical. Apply rolling mean smoothing to the climatology?
#'   Default \code{TRUE}.
#' @param smoothPercentileWidth Width of the rolling mean window for smoothing.
#'   Default \code{31}.
#' @param var Logical. Compute variance climatology? Default \code{FALSE}.
#' @param detrend Logical. Remove a linear trend from each pixel's time series
#'   before computing the climatology? Default \code{FALSE} (fixed-baseline,
#'   Hobday et al. 2016). Set to \code{TRUE} to apply the detrended-baseline
#'   approach (Jacox et al. 2020).
#' @param roundClm Number of decimal places for rounding. Default \code{4}.
#'   Set to \code{FALSE} to disable.
#' @param n_threads Number of threads for parallel computation. Default
#'   \code{NULL}: the session default, half the available cores unless
#'   changed with \code{\link{setHW3threads}} or the
#'   \code{R_HEATWAVE3_NUM_THREADS} environment variable.
#' @param compression Integer from 0 to 9. zlib compression level of the
#'   NetCDF output: 1 (the default) compresses fastest, 9 gives the smallest files
#'   (a few percent smaller), and 0 writes uncompressed files, which are
#'   several times larger but much quicker to write. Gridded outputs are
#'   compressed on \code{n_threads} threads when heatwave3 was built with HDF5.
#' @param skip_bad_files Logical. For multi-file inputs, skip unreadable files
#'   or files with mismatched grids instead of failing. Default \code{FALSE}.
#' @param quiet Logical. Suppress all console output: the progress messages
#'   from the computation and the post-computation summary (head, tail, and
#'   summary statistics of the climatology)? Warnings, such as skipped files,
#'   are still shown. Default \code{FALSE}.
#'
#' @return Invisibly returns the path to the climatology NetCDF
#'   (\code{paste0(name, "_clim.nc")}), or the paths when \code{name} is a
#'   vector. Use \code{\link{hw3_export}} to read it into a \code{data.frame}
#'   or export it to CSV/RDS/Parquet.
#'
#' @export
#'
#' @examples
#' \donttest{
#' sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
#'
#' ts2clm3(file_in = sst_file,
#'         name = file.path(tempdir(), "cape_coast"),
#'         climatologyPeriod = c("1982-01-01", "2011-12-31"))
#'
#' # Heatwave and cold-spell thresholds in one climatology file
#' ts2clm3(file_in = sst_file,
#'         name = file.path(tempdir(), "cape_coast_both"),
#'         climatologyPeriod = c("1982-01-01", "2011-12-31"),
#'         pctile = c(90, 10))
#' }
ts2clm3 <- function(file_in, name,
                    climatologyPeriod,
                    lon_range = NULL,
                    lat_range = NULL,
                    time_range = NULL,
                    depth = NULL,
                    depth_range = NULL,
                    var_name = NULL,
                    maxPadLength = FALSE,
                    windowHalfWidth = 5L,
                    pctile = 90,
                    smoothPercentile = TRUE,
                    smoothPercentileWidth = 31L,
                    var = FALSE,
                    detrend = FALSE,
                    roundClm = 4L,
                    n_threads = NULL,
                    compression = 1L,
                    skip_bad_files = FALSE,
                    quiet = FALSE) {

  if (missing(file_in) || missing(name))
    stop("Both file_in and name must be provided.", call. = FALSE)
  if (missing(climatologyPeriod) || length(climatologyPeriod) != 2)
    stop("climatologyPeriod must be a character vector of length 2.", call. = FALSE)
  if (!is.null(depth) && !is.null(depth_range))
    stop("Specify only one of 'depth' or 'depth_range', not both.", call. = FALSE)
  if (!is.null(depth_range) && length(depth_range) != 2)
    stop("depth_range must be a numeric vector of length 2: c(min_depth, max_depth).",
         call. = FALSE)

  if (length(pctile) == 0 || !length(name) %in% c(1L, length(pctile)))
    stop("Give one 'name' for all percentiles, or one for each.", call. = FALSE)
  if (anyDuplicated(name))
    stop("Each percentile needs its own 'name'.", call. = FALSE)
  if (length(name) == 1 && anyDuplicated(pctile))
    stop("The percentiles must differ.", call. = FALSE)

  file_out <- .hw3_clim_path(name)
  out_dir <- dirname(file_out)
  if (!all(dir.exists(out_dir)))
    stop("Output directory does not exist: ",
         paste(unique(out_dir[!dir.exists(out_dir)]), collapse = ", "), call. = FALSE)

  pad <- if (is.numeric(maxPadLength)) as.integer(maxPadLength) else 0L
  rnd <- if (is.numeric(roundClm)) as.integer(roundClm) else 0L
  vn <- if (is.null(var_name)) "" else var_name
  dp <- if (is.null(depth)) -1L else as.integer(depth)

  # quiet also silences the C++ progress messages (warnings still show)
  old_quiet <- hw3_set_quiet(isTRUE(quiet))
  on.exit(hw3_set_quiet(old_quiet), add = TRUE)

  # Determine input mode: single file, vector of files, or directory
  multi_file <- FALSE
  if (length(file_in) == 1 && dir.exists(file_in)) {
    # Directory: list all .nc and .nc4 files
    file_in <- sort(list.files(file_in, pattern = "\\.(nc|nc4)$",
                               full.names = TRUE))
    if (length(file_in) == 0)
      stop("No .nc or .nc4 files found in the specified directory.", call. = FALSE)
    multi_file <- TRUE
  } else if (length(file_in) > 1) {
    multi_file <- TRUE
  } else {
    if (!file.exists(file_in))
      stop("Input file does not exist: ", file_in, call. = FALSE)
  }

  if (multi_file) {
    hw3_compute_clim_multi(
      files = file_in,
      file_out = file_out,
      var_name = vn,
      climatologyPeriod = climatologyPeriod,
      lon_range = lon_range,
      lat_range = lat_range,
      depth = dp,
      depth_range = depth_range,
      maxPadLength = pad,
      windowHalfWidth = as.integer(windowHalfWidth),
      pctile = as.double(pctile),
      smoothPercentile = smoothPercentile,
      smoothPercentileWidth = as.integer(smoothPercentileWidth),
      compute_var = var,
      roundClm = rnd,
      n_threads = .hw3_nthreads(n_threads),
      compression = .hw3_compression(compression),
      detrend = detrend,
      skip_bad_files = skip_bad_files
    )
  } else {
    hw3_compute_clim(
      file_in = file_in,
      file_out = file_out,
      var_name = vn,
      climatologyPeriod = climatologyPeriod,
      lon_range = lon_range,
      lat_range = lat_range,
      time_range = time_range,
      depth = dp,
      depth_range = depth_range,
      maxPadLength = pad,
      windowHalfWidth = as.integer(windowHalfWidth),
      pctile = as.double(pctile),
      smoothPercentile = smoothPercentile,
      smoothPercentileWidth = as.integer(smoothPercentileWidth),
      compute_var = var,
      roundClm = rnd,
      n_threads = .hw3_nthreads(n_threads),
      compression = .hw3_compression(compression),
      detrend = detrend
    )
  }

  for (f in file_out) .hw3_console_summary(f, quiet = quiet)
  invisible(file_out)
}
