#' Detect marine heatwave events in gridded data
#'
#' Detects marine heatwave (or cold-spell) events for each pixel in a gridded
#' dataset, using climatologies computed by \code{\link{ts2clm3}}. This is the
#' gridded equivalent of \code{heatwaveR::detect_event()}.
#'
#' @param file_in Path to the input NetCDF file containing SST data.
#'   May also be a character vector of file paths or a directory path
#'   containing daily \code{.nc}/\code{.nc4} files.
#' @param name Output base name (a path stem). Events are written to
#'   \code{paste0(name, "_events.nc")}; the per-day products use
#'   \code{"_events_daily.nc"} and \code{"_protoevents.nc"}. The directory must
#'   exist. A vector of names, or of \code{pctile}, runs several analyses; see
#'   \emph{Several analyses}.
#' @param clim_file Path to the climatology NetCDF from \code{\link{ts2clm3}}.
#'   When \code{NULL} (the default), \code{paste0(name, "_clim.nc")} is used.
#'   May be a vector, one for each \code{name}.
#' @param var_name Name of the SST variable. If \code{NULL}, auto-detected.
#' @param lon_range,lat_range Optional numeric vectors of length 2,
#'   \code{c(min, max)}: detect events only in this part of the climatology's
#'   grid, so one climatology (e.g. global) can serve regional runs. The
#'   results equal those of a climatology made for the region alone. If
#'   \code{NULL} (the default), the climatology's whole longitude (latitude)
#'   extent is used.
#' @param time_range Optional character vector of length 2,
#'   \code{c("start", "end")}: detect events only in this period of the SST
#'   (single-file input only). If \code{NULL}, all time steps are used.
#' @param minDuration Minimum duration (days) for an event. Default \code{5}.
#' @param minDuration2 Minimum duration for events that also satisfy
#'   \code{threshClim2}. Used only when \code{threshClim2} is supplied.
#' @param joinAcrossGaps Logical. Join events separated by short gaps?
#'   Default \code{TRUE}.
#' @param maxGap Maximum gap length (days) to join across. Default \code{2}.
#' @param maxGap2 Maximum gap length for the secondary \code{threshClim2}
#'   criterion. Used only when \code{threshClim2} is supplied.
#' @param threshClim2 Optional gridded NetCDF logical criterion for the
#'   secondary event pass, equivalent to \code{heatwaveR::detect_event()}'s
#'   \code{threshClim2}. The file must align with \code{file_in}; non-zero and
#'   non-missing values are treated as \code{TRUE}. May be a single NetCDF file,
#'   a vector of files, or a directory of daily \code{.nc}/\code{.nc4} files.
#' @param threshClim2_var_name Name of the secondary criterion variable. If
#'   \code{NULL}, it is auto-detected.
#' @param coldSpells Logical. Detect cold-spells instead of heatwaves?
#'   Default \code{FALSE}. May be a vector, one for each \code{name} or
#'   \code{pctile}.
#' @param category Logical. Compute Hobday et al. (2018) severity categories
#'   (I Moderate through IV Extreme) inline during detection? Categories are
#'   written to the event NetCDF as additional variables. Default \code{FALSE}.
#' @param hemisphere Character. Season-naming convention: \code{"south"}
#'   (default, austral: DJF = Summer) or \code{"north"} (boreal:
#'   DJF = Winter). Only used when \code{category = TRUE}.
#' @param roundRes Number of decimal places for rounding event metrics.
#'   Default \code{4}.
#' @param daily Per-day output control, one of \code{"none"} (default; only the
#'   event table), \code{"also"} (event table plus a per-day NetCDF), or
#'   \code{"only"} (per-day NetCDF, no event table). The per-day product is
#'   written to \code{paste0(name, "_events_daily.nc")} and contains \code{temp},
#'   \code{seas}, \code{thresh}, \code{intensity} (\code{temp - seas}),
#'   \code{event}, \code{event_no}, and the daily Hobday (2018) \code{category}
#'   (1 = I Moderate ... 4 = IV Extreme) on event days above the threshold;
#'   other days, including short exceedances that are not events, have no
#'   category (stored as 0, read as \code{NA}).
#' @param slim Logical. With \code{daily = "also"} or \code{"only"}, write
#'   only \code{intensity} and \code{category} to the per-day file (no
#'   \code{temp}, \code{seas}, \code{thresh}, \code{event} or
#'   \code{event_no}): about half the size, and quicker to write. The
#'   dropped variables can be rebuilt from the SST and climatology files.
#'   Default \code{FALSE}.
#' @param protoEvent Logical. Write the per-day proto-event series to
#'   \code{paste0(name, "_protoevents.nc")} instead of the event table,
#'   mirroring \code{heatwaveR::detect_event(protoEvents = TRUE)}. Variables:
#'   \code{temp}, \code{seas}, \code{thresh}, \code{threshCriterion},
#'   \code{durationCriterion}, \code{event}, \code{event_no}. Mutually exclusive
#'   with \code{daily}. Default \code{FALSE}.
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
#'   summary statistics of each product written)? Warnings, such as skipped
#'   files, are still shown. Default \code{FALSE}.
#'
#' @param pctile Percentile of the threshold to use. Needed only when
#'   \code{clim_file} holds several (see \code{\link{ts2clm3}}); \code{NULL}
#'   (the default) uses the only one. May be a vector: one for each \code{name},
#'   or several for one \code{name} (see \emph{Several analyses}).
#'
#' @section Several analyses:
#' Heatwaves and cold-spells (or any set of percentiles) can be detected from
#' one read of the SST, in two ways. Every other argument applies to all
#' analyses, and the results are identical to those of separate calls.
#'
#' With one \code{name} and several \code{pctile}s (and one \code{coldSpells}
#' for all or one for each), the per-day values that do not depend on the
#' percentile are computed and stored only once. The climatology file must hold
#' every percentile. Each has its own event table,
#' \code{paste0(name, "_p90_events.nc")} etc., and all share one per-day file,
#' in which \code{temp}, \code{seas} and \code{intensity} appear once and the
#' other variables once for each percentile: \code{category_p90},
#' \code{category_p10}, \code{event_p90}, etc.
#'
#' With several \code{name}s, each has its own files. Give \code{clim_file},
#' \code{pctile} and \code{coldSpells} either one value for all or one for each.
#' The climatologies must be on the same grid.
#' @param roundVal Decimal places of the category limits (see
#'   \code{\link{category3}}). Default \code{4}.
#'
#' @return Invisibly returns a named character vector of the NetCDF files
#'   written (a subset of \code{events}, \code{daily}, \code{protoevents}), or a
#'   list of these, one for each \code{name}, when there are several. With
#'   several \code{pctile}s for one \code{name}, the event tables are named
#'   \code{events_p90}, \code{events_p10}, etc. Use
#'   \code{\link{hw3_export}} to read any of them into a \code{data.frame} or to
#'   export to CSV/RDS/Parquet.
#'
#' @export
#'
#' @examples
#' \donttest{
#' sst_file <- system.file("extdata/sst_test.nc", package = "heatwave3")
#' stem <- file.path(tempdir(), "demo")
#'
#' ts2clm3(sst_file, name = stem,
#'         climatologyPeriod = c("1982-01-01", "2011-12-31"))
#'
#' detect_event3(sst_file, name = stem)                 # demo_events.nc
#' detect_event3(sst_file, name = stem, daily = "also")  # + demo_events_daily.nc
#'
#' # Heatwaves and cold-spells, reading the SST once
#' ts2clm3(sst_file, name = stem, pctile = c(90, 10),
#'         climatologyPeriod = c("1982-01-01", "2011-12-31"))
#' detect_event3(sst_file, name = stem, pctile = c(90, 10),
#'               coldSpells = c(FALSE, TRUE), daily = "also")
#' }
detect_event3 <- function(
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
) {
  if (missing(file_in) || missing(name)) {
    stop("file_in and name must both be provided.", call. = FALSE)
  }
  daily <- match.arg(daily)
  if (isTRUE(slim) && daily == "none") {
    stop("'slim' applies to the per-day file: set daily = \"also\" or \"only\".",
         call. = FALSE)
  }
  if (protoEvent && daily != "none") {
    stop("Set only one of 'protoEvent' or 'daily' (\"also\"/\"only\"); ",
         "they are mutually exclusive.", call. = FALSE)
  }

  if (is.null(clim_file)) clim_file <- .hw3_clim_path(name)
  an <- .hw3_analyses(name, clim_file, if (is.null(pctile)) NA_real_ else pctile,
                      coldSpells, daily, protoEvent)
  clim_file <- an$clim_file
  if (!all(file.exists(clim_file))) {
    stop("Climatology file does not exist: ", clim_file[!file.exists(clim_file)][1],
         ". It defaults to paste0(name, \"_clim.nc\"); pass 'clim_file' to ",
         "override.", call. = FALSE)
  }

  hemisphere <- match.arg(hemisphere, c("south", "north"))
  south <- hemisphere == "south"
  vn <- if (is.null(var_name)) "" else var_name
  t2_vn <- if (is.null(threshClim2_var_name)) "" else threshClim2_var_name

  # quiet also silences the C++ progress messages (warnings still show)
  old_quiet <- hw3_set_quiet(isTRUE(quiet))
  on.exit(hw3_set_quiet(old_quiet), add = TRUE)

  multi_file <- FALSE
  if (length(file_in) == 1 && dir.exists(file_in)) {
    file_in <- sort(list.files(
      file_in,
      pattern = "\\.(nc|nc4)$",
      full.names = TRUE
    ))
    if (length(file_in) == 0) {
      stop(
        "No .nc or .nc4 files found in the specified directory.",
        call. = FALSE
      )
    }
    multi_file <- TRUE
  } else if (length(file_in) > 1) {
    multi_file <- TRUE
  }

  if (multi_file && !is.null(time_range)) {
    stop("time_range applies to single-file input only.", call. = FALSE)
  }

  thresh2_files <- NULL
  if (!is.null(threshClim2)) {
    thresh2_files <- .resolve_nc_input(threshClim2, "threshClim2")
    if (!multi_file && length(thresh2_files) > 1) {
      stop(
        "threshClim2 may only contain multiple files when file_in is also ",
        "a directory or vector of files.",
        call. = FALSE
      )
    }
  }

  if (multi_file) {
    hw3_detect_events_multi(
      files = file_in,
      clim_file = clim_file,
      events_file = an$events,
      var_name = vn,
      minDuration = as.integer(minDuration),
      minDuration2 = as.integer(minDuration2),
      joinAcrossGaps = joinAcrossGaps,
      maxGap = as.integer(maxGap),
      maxGap2 = as.integer(maxGap2),
      coldSpells = an$coldSpells,
      roundRes = as.integer(roundRes),
      n_threads = .hw3_nthreads(n_threads),
      compression = .hw3_compression(compression),
      category = category,
      southHemisphere = south,
      threshClim2_files = thresh2_files,
      threshClim2_var_name = t2_vn,
      skip_bad_files = skip_bad_files,
      daily_file = an$daily,
      proto_file = an$protoevents,
      slim = isTRUE(slim),
      pctile = an$pctile,
      roundVal = as.integer(roundVal),
      lon_range = lon_range,
      lat_range = lat_range
    )
  } else {
    if (!file.exists(file_in)) {
      stop("SST file does not exist: ", file_in, call. = FALSE)
    }
    hw3_detect_events(
      file_in = file_in,
      clim_file = clim_file,
      events_file = an$events,
      var_name = vn,
      minDuration = as.integer(minDuration),
      minDuration2 = as.integer(minDuration2),
      joinAcrossGaps = joinAcrossGaps,
      maxGap = as.integer(maxGap),
      maxGap2 = as.integer(maxGap2),
      coldSpells = an$coldSpells,
      roundRes = as.integer(roundRes),
      n_threads = .hw3_nthreads(n_threads),
      compression = .hw3_compression(compression),
      category = category,
      southHemisphere = south,
      threshClim2_file = if (is.null(thresh2_files)) "" else thresh2_files[1],
      threshClim2_var_name = t2_vn,
      daily_file = an$daily,
      proto_file = an$protoevents,
      slim = isTRUE(slim),
      pctile = an$pctile,
      roundVal = as.integer(roundVal),
      lon_range = lon_range,
      lat_range = lat_range,
      time_range = time_range
    )
  }

  # Report the products actually written, summarise each, and return their
  # paths invisibly.
  written <- .hw3_written(an)
  for (f in unlist(written)) .hw3_console_summary(f, quiet = quiet)
  invisible(if (length(written) == 1) written[[1]] else written)
}

# Settings and output paths of each analysis: one per name, or one per 'pctile'
# when a single name has several, which then share one file of each gridded
# product. A non-empty path tells the C++ layer to write that product; "" skips it.
.hw3_analyses <- function(name, clim_file, pctile, coldSpells, daily, protoEvent) {
  if (length(name) == 0 || anyDuplicated(name)) {
    stop("Each analysis needs its own 'name'.", call. = FALSE)
  }
  shared <- length(name) == 1 && length(pctile) > 1
  n <- if (shared) length(pctile) else length(name)
  suffix <- if (shared) sprintf("_p%.10g", as.double(pctile)) else rep("", n)
  if (shared && (anyNA(pctile) || anyDuplicated(suffix))) {
    stop("Each 'pctile' must be a different percentile.", call. = FALSE)
  }
  if (shared && length(clim_file) != 1) {
    stop("Give one 'clim_file', which holds every 'pctile', for one 'name'.",
         call. = FALSE)
  }
  each <- function(x, what) {
    if (!length(x) %in% c(1L, n)) {
      stop("Give one '", what, "' for all ", if (shared) "percentiles" else "names",
           ", or one for each.", call. = FALSE)
    }
    rep_len(x, n)
  }
  out_dir <- dirname(name)
  if (!all(dir.exists(out_dir))) {
    stop("Output directory does not exist: ", out_dir[!dir.exists(out_dir)][1],
         call. = FALSE)
  }
  none <- rep("", n)
  list(
    clim_file = each(clim_file, "clim_file"),
    pctile = as.double(each(pctile, "pctile")),
    coldSpells = each(coldSpells, "coldSpells"),
    events = if (protoEvent || daily == "only") none else .hw3_events_path(paste0(name, suffix)),
    daily = if (daily %in% c("also", "only")) rep_len(.hw3_daily_path(name), n) else none,
    protoevents = if (protoEvent) rep_len(.hw3_proto_path(name), n) else none,
    suffix = suffix
  )
}

# Paths written for each name (no events file when no events were detected)
.hw3_written <- function(an) {
  if (nzchar(an$suffix[1])) {
    events <- an$events
    names(events) <- paste0("events", an$suffix)
    w <- c(events, daily = an$daily[1], protoevents = an$protoevents[1])
    w <- w[nzchar(w)]
    return(list(w[file.exists(w)]))
  }
  lapply(seq_along(an$clim_file), function(i) {
    w <- c(events = an$events[i], daily = an$daily[i], protoevents = an$protoevents[i])
    w <- w[nzchar(w)]
    w[file.exists(w)]
  })
}

.resolve_nc_input <- function(path, arg_name) {
  if (length(path) == 1 && dir.exists(path)) {
    files <- sort(list.files(path, pattern = "\\.(nc|nc4)$", full.names = TRUE))
    if (length(files) == 0) {
      stop(
        "No .nc or .nc4 files found in ", arg_name, " directory.",
        call. = FALSE
      )
    }
    return(files)
  }

  missing_files <- path[!file.exists(path)]
  if (length(missing_files) > 0) {
    stop(
      arg_name, " file does not exist: ", missing_files[1],
      call. = FALSE
    )
  }

  path
}

# Internal helper: read event NetCDF into a tidy data.frame
.read_event_df <- function(event_file) {
  ev <- hw3_read_event_nc(event_file)
  .event_df_from_indices(ev, seq_len(ev$nevents))
}

.event_df_from_indices <- function(ev, idx) {
  ref_date <- as.Date("1970-01-01") + (ev$ref_date_jd - 2440588L)

  cat_labels <- c("I Moderate", "II Strong", "III Severe", "IV Extreme")
  sea_labels <- c("Summer", "Fall", "Winter", "Spring")

  df <- data.frame(
    lon = ev$lon[idx],
    lat = ev$lat[idx],
    pixel_index = ev$pixel_index[idx],
    event_no = ev$event_no[idx],
    date_start = ref_date + ev$date_start[idx],
    date_peak = ref_date + ev$date_peak[idx],
    date_end = ref_date + ev$date_end[idx],
    duration = ev$duration[idx],
    intensity_mean = ev$intensity_mean[idx],
    intensity_max = ev$intensity_max[idx],
    intensity_var = ev$intensity_var[idx],
    intensity_cumulative = ev$intensity_cumulative[idx],
    intensity_mean_relThresh = ev$intensity_mean_relThresh[idx],
    intensity_max_relThresh = ev$intensity_max_relThresh[idx],
    intensity_var_relThresh = ev$intensity_var_relThresh[idx],
    intensity_cumulative_relThresh = ev$intensity_cumulative_relThresh[idx],
    intensity_mean_abs = ev$intensity_mean_abs[idx],
    intensity_max_abs = ev$intensity_max_abs[idx],
    intensity_var_abs = ev$intensity_var_abs[idx],
    intensity_cumulative_abs = ev$intensity_cumulative_abs[idx],
    rate_onset = ev$rate_onset[idx],
    rate_decline = ev$rate_decline[idx],
    stringsAsFactors = FALSE
  )

  if (length(ev$depth) > 0) {
    df$depth <- ev$depth[idx]
  }

  # Missing metrics (e.g. rates for events at the edges of the series) are NA,
  # as in heatwaveR
  for (v in names(df)) if (is.double(df[[v]])) df[[v]][is.nan(df[[v]])] <- NA_real_

  if (.hw3_has_categories(ev)) {
    cat_lookup <- c(NA_character_, cat_labels)
    df$category <- cat_lookup[ev$category[idx] + 1L]
    df$p_moderate <- ev$p_moderate[idx]
    df$p_strong <- ev$p_strong[idx]
    df$p_severe <- ev$p_severe[idx]
    df$p_extreme <- ev$p_extreme[idx]
    df$season <- sea_labels[ev$season[idx]]
  }

  df
}
