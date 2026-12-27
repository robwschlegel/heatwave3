#' All-in-one marine heatwave detection for gridded data
#'
#' The primary entry point for \code{heatwave3}. Runs
#' \code{\link{ts2clm3}} followed by \code{\link{detect_event3}} in a
#' single call, reading the input only once, with optional inline category
#' computation.
#'
#' @param file_in Path to input NetCDF file (or directory/vector of daily files).
#' @param name Output base name (a path stem) shared by both stages. Produces
#'   \code{paste0(name, "_clim.nc")} and \code{paste0(name, "_events.nc")} (plus
#'   the per-day products; see \code{daily} and \code{protoEvent}). The
#'   directory must exist. A vector of names, with one \code{pctile} for each,
#'   runs several analyses from the one read and writes separate files for each.
#'   To share files between percentiles, give one name; see \code{pctile}.
#' @param climatologyPeriod Character vector of length 2 with start and end
#'   dates of the baseline period, for example \code{c("1991-01-01", "2020-12-31")}.
#' @param var_name Name of the SST variable. If \code{NULL}, auto-detected.
#' @param lon_range Optional \code{c(min, max)} longitude range.
#' @param lat_range Optional \code{c(min, max)} latitude range.
#' @param time_range Optional \code{c("start", "end")} date range: only these
#'   days are read, for the climatology and for event detection (single-file
#'   input only).
#' @param depth Optional depth/level index for 4D data.
#' @param depth_range Optional numeric vector of length 2:
#'   \code{c(min_depth, max_depth)}. Runs the climatology and event detection
#'   natively across this contiguous band of depth levels instead of a
#'   single squeezed level -- see \code{\link{ts2clm3}}'s \code{depth_range}
#'   for details. Mutually exclusive with \code{depth}. Compatible with
#'   \code{daily}/\code{protoEvent}: the per-day product gains a \code{depth}
#'   dimension the same way the climatology and event files do.
#' @param maxPadLength Max consecutive NAs to interpolate. Default \code{FALSE}.
#' @param windowHalfWidth Half-width of climatology window. Default \code{5}.
#' @param pctile Percentile for threshold. Default \code{90} (heatwaves);
#'   use \code{10} for cold-spells. A vector runs several analyses from the one
#'   read, e.g. \code{pctile = c(90, 10), coldSpells = c(FALSE, TRUE)}. With one
#'   \code{name} they share one climatology file and one per-day file, in which
#'   the values common to all are stored once; see \emph{Several analyses} in
#'   \code{\link{detect_event3}}.
#' @param smoothPercentile Apply rolling mean smoothing? Default \code{TRUE}.
#' @param smoothPercentileWidth Smoothing window width. Default \code{31}.
#' @param detrend Logical. Remove a linear trend before climatology calculation?
#'   Default \code{FALSE}.
#' @param minDuration Minimum event duration in days. Default \code{5}.
#' @param minDuration2 Secondary minimum duration. See
#'   \code{\link{detect_event3}}.
#' @param joinAcrossGaps Join events across short gaps? Default \code{TRUE}.
#' @param maxGap Maximum gap length to join. Default \code{2}.
#' @param maxGap2 Secondary maximum gap length. See
#'   \code{\link{detect_event3}}.
#' @param threshClim2 Optional gridded NetCDF logical criterion for secondary
#'   event detection. See \code{\link{detect_event3}}.
#' @param threshClim2_var_name Name of the \code{threshClim2} variable. If
#'   \code{NULL}, it is auto-detected.
#' @param coldSpells Detect cold-spells? Default \code{FALSE}. May be a vector, one
#'   for each \code{pctile}.
#' @param category Logical. Compute Hobday et al. (2018) severity categories
#'   inline? Default \code{FALSE}.
#' @param hemisphere Character. \code{"south"} (default) or \code{"north"}.
#' @param roundClm Decimal places for climatology rounding. Default \code{4}.
#' @param roundRes Decimal places for event metric rounding. Default \code{4}.
#' @param daily Per-day output control: \code{"none"} (default), \code{"also"},
#'   or \code{"only"}. See \code{\link{detect_event3}}.
#' @param slim Logical. Per-day file with only \code{intensity} and
#'   \code{category}; see \code{\link{detect_event3}}. Default \code{FALSE}.
#' @param protoEvent Logical. Write the per-day proto-event series
#'   (\code{paste0(name, "_protoevents.nc")}) instead of the event table. See
#'   \code{\link{detect_event3}}. Default \code{FALSE}.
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
#'   and the post-computation summaries? Warnings, such as skipped files, are
#'   still shown. Default \code{FALSE}.
#' @param roundVal Decimal places of the category limits (see
#'   \code{\link{category3}}). Default \code{4}.
#'
#' @return Invisibly returns a named character vector of the NetCDF files
#'   written (\code{clim} plus a subset of \code{events}, \code{daily},
#'   \code{protoevents}), or a list of these, one for each \code{name}, when
#'   there are several. With several \code{pctile}s for one \code{name}, the
#'   event tables are named \code{events_p90}, \code{events_p10}, etc. Use
#'   \code{\link{hw3_export}} to read or export any of
#'   them.
#'
#' @export
#'
#' @examples
#' \donttest{
#' sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
#'
#' detect3(sst_file, name = file.path(tempdir(), "demo"),
#'         climatologyPeriod = c("1982-01-01", "2011-12-31"))
#' }
detect3 <- function(file_in, name,
                    climatologyPeriod,
                    var_name = NULL,
                    lon_range = NULL, lat_range = NULL,
                    time_range = NULL, depth = NULL,
                    depth_range = NULL,
                    maxPadLength = FALSE,
                    windowHalfWidth = 5L,
                    pctile = 90,
                    smoothPercentile = TRUE,
                    smoothPercentileWidth = 31L,
                    detrend = FALSE,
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
                    roundClm = 4L,
                    roundRes = 4L,
                    daily = c("none", "also", "only"),
                    slim = FALSE,
                    protoEvent = FALSE,
                    n_threads = NULL,
                    compression = 1L,
                    skip_bad_files = FALSE,
                    quiet = FALSE,
                    roundVal = 4L) {

  daily <- match.arg(daily)
  if (isTRUE(slim) && daily == "none") {
    stop("'slim' applies to the per-day file: set daily = \"also\" or \"only\".",
         call. = FALSE)
  }

  if (missing(file_in) || missing(name))
    stop("Both file_in and name must be provided.", call. = FALSE)
  if (missing(climatologyPeriod) || length(climatologyPeriod) != 2)
    stop("climatologyPeriod must be a character vector of length 2.", call. = FALSE)
  if (!is.null(depth) && !is.null(depth_range))
    stop("Specify only one of 'depth' or 'depth_range', not both.", call. = FALSE)
  if (!is.null(depth_range) && length(depth_range) != 2)
    stop("depth_range must be a numeric vector of length 2: c(min_depth, max_depth).",
         call. = FALSE)
  if (protoEvent && daily != "none") {
    stop("Set only one of 'protoEvent' or 'daily' (\"also\"/\"only\"); ",
         "they are mutually exclusive.", call. = FALSE)
  }
  hemisphere <- match.arg(hemisphere, c("south", "north"))
  if (!length(name) %in% c(1L, length(pctile)))
    stop("detect3() needs one 'pctile' for each 'name'.", call. = FALSE)
  an <- .hw3_analyses(name, .hw3_clim_path(name), pctile, coldSpells, daily, protoEvent)

  multi <- length(file_in) > 1 || dir.exists(file_in)
  files <- if (multi && length(file_in) == 1) .resolve_nc_input(file_in, "file_in") else file_in
  if (!multi && !file.exists(files))
    stop("Input file does not exist: ", files, call. = FALSE)
  if (multi && !is.null(time_range))
    stop("time_range applies to single-file input only.", call. = FALSE)
  thresh2_files <- if (!is.null(threshClim2)) .resolve_nc_input(threshClim2, "threshClim2")
  if (!multi && length(thresh2_files) > 1) {
    stop("threshClim2 may only contain multiple files when file_in is also ",
         "a directory or vector of files.", call. = FALSE)
  }

  # quiet also silences the C++ progress messages (warnings still show)
  old_quiet <- hw3_set_quiet(isTRUE(quiet))
  on.exit(hw3_set_quiet(old_quiet), add = TRUE)

  # The input is read once, for the climatology and for every detection
  hw3_detect_all(
    files = files,
    multi = multi,
    var_name = if (is.null(var_name)) "" else var_name,
    climatologyPeriod = climatologyPeriod,
    lon_range = lon_range,
    lat_range = lat_range,
    time_range = time_range,
    depth = if (is.null(depth)) -1L else as.integer(depth),
    depth_range = depth_range,
    maxPadLength = if (is.numeric(maxPadLength)) as.integer(maxPadLength) else 0L,
    windowHalfWidth = as.integer(windowHalfWidth),
    smoothPercentile = smoothPercentile,
    smoothPercentileWidth = as.integer(smoothPercentileWidth),
    roundClm = if (is.numeric(roundClm)) as.integer(roundClm) else 0L,
    detrend = detrend,
    clim_file = an$clim_file,
    pctile = an$pctile,
    coldSpells = an$coldSpells,
    events_file = an$events,
    daily_file = an$daily,
    proto_file = an$protoevents,
    minDuration = as.integer(minDuration),
    minDuration2 = as.integer(minDuration2),
    joinAcrossGaps = joinAcrossGaps,
    maxGap = as.integer(maxGap),
    maxGap2 = as.integer(maxGap2),
    roundRes = as.integer(roundRes),
    category = category,
    southHemisphere = hemisphere == "south",
    threshClim2_files = thresh2_files,
    threshClim2_var_name = if (is.null(threshClim2_var_name)) "" else threshClim2_var_name,
    slim = isTRUE(slim),
    n_threads = .hw3_nthreads(n_threads),
    compression = .hw3_compression(compression),
    skip_bad_files = skip_bad_files,
    roundVal = as.integer(roundVal)
  )

  written <- Map(function(clim, w) c(clim = clim, w), unique(an$clim_file),
                 .hw3_written(an), USE.NAMES = FALSE)
  for (f in unlist(written)) .hw3_console_summary(f, quiet = quiet)
  invisible(if (length(written) == 1) written[[1]] else written)
}
