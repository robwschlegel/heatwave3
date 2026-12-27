"""Event detection (ports of R/detect_event3.R, R/detect3.R, R/exceedance3.R,
R/detect_event_array3.R)."""

from __future__ import annotations

import os
import tempfile
from contextlib import ExitStack

import numpy as np

from . import _core
from ._utils import (check_out_dir, choose, clim_path, compression_level, daily_path, date_strings,
                     events_path, int_or_zero, is_multi, list_nc, nthreads, pair, proto_path,
                     quiet_core, resolve_input)
from ._zarr import (check_zarr_out, clim_extent, clim_input, is_zarr, nc_input, set_source,
                    zarr_copies)
from .export import console_summary


def detect_event3(file_in, name, clim_file=None, var_name=None, lon_range=None,
                  lat_range=None, time_range=None, minDuration=5, minDuration2=None, joinAcrossGaps=True, maxGap=2, maxGap2=None,
                  threshClim2=None, threshClim2_var_name=None, coldSpells=False,
                  category=False, hemisphere="south", roundRes=4, daily="none",
                  slim=False, protoEvent=False, n_threads=None, compression=1,
                  skip_bad_files=False, quiet=False, zarr_out=None, pctile=None,
                  roundVal=4):
    """Detect marine heatwaves (or cold-spells) in gridded data.

    The gridded equivalent of ``heatwaveR::detect_event()``, using a
    climatology from :func:`ts2clm3`.

    Parameters
    ----------
    file_in : str, path-like, or list of these
        SST NetCDF file, directory of daily files, list of files, or a Zarr
        store (read over the climatology's extent; see :func:`ts2clm3`).
    name : str, path-like, or list of these
        Output path stem. Events go to ``<name>_events.nc``; per-day products
        to ``<name>_events_daily.nc`` and ``<name>_protoevents.nc``. A list,
        here or for ``pctile``, runs several analyses (see Notes).
    clim_file : str or list of str, optional
        Climatology from :func:`ts2clm3`, as NetCDF or as a Zarr store (a
        heatwave3 climatology: ``seas``/``thresh`` on lon, lat, doy and
        optionally depth); defaults to ``<name>_clim.nc``. May be a list, one
        for each ``name``.
    var_name : str, optional
        SST variable name; auto-detected when ``None``.
    lon_range, lat_range : (min, max), optional
        Detect events only in this part of the climatology's grid, so one
        climatology (e.g. global) can serve regional runs. The results equal
        those of a climatology made for the region alone. ``None`` (the
        default) uses the climatology's whole longitude (latitude) extent.
    time_range : (start, end) dates, optional
        Detect events only in this period of the SST (single-file input
        only).
    minDuration : int
        Minimum event duration (days).
    minDuration2 : int, optional
        Minimum duration for the ``threshClim2`` pass; defaults to ``minDuration``.
    joinAcrossGaps : bool
        Join events separated by short gaps?
    maxGap : int
        Maximum gap (days) to join across.
    maxGap2 : int, optional
        Maximum gap for the ``threshClim2`` pass; defaults to ``maxGap``.
    threshClim2 : str, path-like, or list of these, optional
        Gridded logical criterion for a secondary pass (non-zero = True),
        aligned with ``file_in``; may also be a Zarr store.
    threshClim2_var_name : str, optional
        Variable name in ``threshClim2``; auto-detected when ``None``.
    coldSpells : bool or list of bool
        Detect cold-spells instead of heatwaves. May be a list, one for each
        ``name`` or ``pctile``.
    category : bool
        Compute Hobday et al. (2018) categories inline.
    hemisphere : {"south", "north"}
        Season naming (used when ``category=True``).
    roundRes : int
        Decimal places for event metrics.
    daily : {"none", "also", "only"}
        Also (or only) write the per-day series: temp, seas, thresh,
        intensity, event, event_no, and the daily Hobday (2018) category on
        event days above the threshold (missing on all other days).
    slim : bool
        With ``daily`` = ``"also"`` or ``"only"``, write only ``intensity`` and
        ``category`` to the per-day file (no temp, seas, thresh, event or
        event_no): about half the size, and quicker to write. The
        dropped variables can be rebuilt from the SST and climatology files.
    protoEvent : bool
        Write the per-day proto-event series instead of the event table.
        Mutually exclusive with ``daily``.
    n_threads : int, optional
        Threads for the per-pixel computation. ``None`` (the default) uses
        the session default: half the available cores, unless changed with
        :func:`setHW3threads` or the ``HEATWAVE3_NUM_THREADS`` environment
        variable.
    compression : int
        zlib compression level of the NetCDF output, 0 to 9: 1 (the default)
        compresses fastest, 9 gives the smallest files (a few percent
        smaller), and 0 writes uncompressed files, which are several times
        larger but much quicker to write. Gridded outputs are compressed on
        ``n_threads`` threads when heatwave3 was built with HDF5.
    skip_bad_files : bool
        For multi-file input, skip unreadable or mismatched files.
    quiet : bool
        Suppress all console output: the progress messages from the
        computation and the post-computation summary. Warnings, such as
        skipped files, are still shown.
    zarr_out : str or path-like, optional
        Python only. Also copy each NetCDF product written to a Zarr store
        ``<zarr_out>/<file name>.zarr`` (e.g. ``<name>_clim.zarr``), as
        :func:`hw3_export` does with a ``.zarr`` ``file_out``. A local
        directory, which must exist, or a URL such as ``s3://bucket/run1``
        (needs ``pip install 'heatwave3[zarr]'``; ``s3://`` also needs
        ``s3fs``). The NetCDF files are kept, and returned as before.
    pctile : float or list of float, optional
        Percentile of the threshold to use. Needed only when ``clim_file``
        holds several (see :func:`ts2clm3`); ``None`` uses the only one. May
        be a list: one for each ``name``, or several for one ``name`` (see
        Notes).
    roundVal : int
        Decimal places of the category limits (see :func:`category3`).

    Returns
    -------
    dict or list of dict
        Paths of the products written, keyed ``"events"``, ``"daily"`` and/or
        ``"protoevents"`` (the events file is skipped when there are no events);
        a list of these when ``name`` is a list. With several ``pctile`` for
        one ``name``, the event tables are keyed ``"events_p90"``,
        ``"events_p10"``, etc. Use :func:`hw3_export` to read them.

    Notes
    -----
    Heatwaves and cold-spells (or any set of percentiles) can be detected from
    one read of the SST, in two ways. Every other argument applies to all
    analyses, and the results are identical to those of separate calls.

    With one ``name`` and several ``pctile`` (and one ``coldSpells`` for all or
    one for each), the per-day values that do not depend on the percentile are
    computed and stored only once:

    >>> detect_event3(sst, "x", pctile=[90, 10], coldSpells=[False, True],
    ...               daily="also")  # doctest: +SKIP

    The climatology file must hold every percentile. Each has its own event
    table, ``x_p90_events.nc`` and ``x_p10_events.nc``, and both share one
    per-day file, ``x_events_daily.nc``, in which ``temp``, ``seas`` and
    ``intensity`` appear once and the other variables once for each percentile:
    ``category_p90``, ``category_p10``, ``event_p90``, etc.

    With several names, each has its own files. Give ``clim_file``, ``pctile``
    and ``coldSpells`` either one value for all or one for each. The
    climatologies must be on the same grid.
    """
    minDuration2 = minDuration if minDuration2 is None else minDuration2
    maxGap2 = maxGap if maxGap2 is None else maxGap2
    daily = choose(daily, ("none", "also", "only"), "daily")
    if slim and daily == "none":
        raise ValueError("'slim' applies to the per-day file: set daily = \"also\" or \"only\".")
    if protoEvent and daily != "none":
        raise ValueError("Set only one of 'protoEvent' or 'daily' (\"also\"/\"only\"); "
                         "they are mutually exclusive.")

    names, single = _names(name)
    if clim_file is None:
        clim_file = [clim_path(n) for n in names]
    an = _analyses(names, clim_file, pctile, coldSpells, daily, protoEvent)
    for f in an["clim_file"]:
        if not is_zarr(f) and not os.path.exists(f):
            raise FileNotFoundError(
                f"Climatology file does not exist: {f}. It defaults to "
                "<name>_clim.nc; pass 'clim_file' to override.")
    check_zarr_out(zarr_out)

    south = choose(hemisphere, ("south", "north"), "hemisphere") == "south"
    vn = "" if var_name is None else var_name
    t2_vn = "" if threshClim2_var_name is None else threshClim2_var_name

    multi = not is_zarr(file_in) and (is_multi(file_in) or os.path.isdir(file_in))
    if multi:
        files, _ = resolve_input(file_in)
    if multi and time_range is not None:
        raise ValueError("time_range applies to single-file input only.")
    lon_range, lat_range = pair(lon_range, "lon_range"), pair(lat_range, "lat_range")
    time_range = None if time_range is None else date_strings(time_range)
    thresh2 = None
    if threshClim2 is not None and not is_zarr(threshClim2):
        thresh2 = _resolve_nc_input(threshClim2, "threshClim2")
        if not multi and len(thresh2) > 1:
            raise ValueError("threshClim2 may only contain multiple files when file_in is "
                             "also a directory or vector of files.")

    if not multi and not is_zarr(file_in) and not os.path.exists(os.fspath(file_in)):
        raise FileNotFoundError(f"SST file does not exist: {os.fspath(file_in)}")
    # A Zarr store is read over the climatology's extent, which the C++ then
    # matches exactly (as for any NetCDF)
    tmp_dir = os.path.dirname(os.path.abspath(events_path(names[0])))
    source = file_in
    with ExitStack() as stack:
        local = {f: stack.enter_context(clim_input(f, tmp_dir, lon_range, lat_range))
                 for f in dict.fromkeys(an["clim_file"])}
        zarr_ext = {}
        if is_zarr(file_in) or is_zarr(threshClim2):
            zarr_ext = clim_extent(local[an["clim_file"][0]])
            zarr_ext.update({k: v for k, v in (("lon_range", lon_range),
                                               ("lat_range", lat_range)) if v is not None})
            zarr_ext["time_range"] = time_range
        if is_zarr(file_in):
            file_in, var_name, _ = stack.enter_context(
                nc_input(file_in, tmp_dir, var_name, quiet=quiet, **zarr_ext))
            vn = var_name
        if is_zarr(threshClim2):
            t2, t2_vn, _ = stack.enter_context(
                nc_input(threshClim2, tmp_dir, threshClim2_var_name, quiet=quiet, **zarr_ext))
            thresh2 = [t2]
        args = dict(_core_args(an), clim_file=[local[f] for f in an["clim_file"]], var_name=vn,
                    minDuration=int(minDuration), minDuration2=int(minDuration2),
                    joinAcrossGaps=bool(joinAcrossGaps), maxGap=int(maxGap),
                    maxGap2=int(maxGap2), roundRes=int(roundRes),
                    n_threads=nthreads(n_threads), compression=compression_level(compression),
                    category=bool(category), southHemisphere=south,
                    threshClim2_var_name=t2_vn, slim=bool(slim), lon_range=lon_range, lat_range=lat_range,
                    roundVal=int(roundVal))
        with quiet_core(quiet):
            if multi:
                _core.hw3_detect_events_multi(files, threshClim2_files=thresh2,
                                              skip_bad_files=bool(skip_bad_files), **args)
            else:
                _core.hw3_detect_events(os.fspath(file_in),
                                        threshClim2_file="" if thresh2 is None else thresh2[0],
                                        time_range=time_range, **args)

    return _finish(_written(an), single, source, zarr_out, quiet)


def _names(name):
    """The output names as a list, and whether a single one was given."""
    single = isinstance(name, (str, os.PathLike))
    names = [os.fspath(n) for n in ([name] if single else name)]
    if not names or len(set(names)) != len(names):
        raise ValueError("Each analysis needs its own 'name'.")
    return names, single


def _analyses(names, clim_file, pctile, coldSpells, daily, protoEvent):
    """Settings and output paths of each analysis, as lists with one element
    per name, or per ``pctile`` when a single name has several, which then share
    one file of each gridded product. A non-empty path tells the C++ layer to
    write that product."""
    def as_list(x):
        return [x] if isinstance(x, (str, os.PathLike)) or np.ndim(x) == 0 else list(x)

    pctile = [np.nan if p is None else float(p) for p in as_list(pctile)]
    shared = len(names) == 1 and len(pctile) > 1
    n = len(pctile) if shared else len(names)
    suffix = [f"_p{p:.10g}" for p in pctile] if shared else [""] * n
    if shared and (np.isnan(pctile).any() or len(set(suffix)) != n):
        raise ValueError("Each 'pctile' must be a different percentile.")
    if shared and len(as_list(clim_file)) != 1:
        raise ValueError("Give one 'clim_file', which holds every 'pctile', for one 'name'.")

    def each(x, what):
        x = as_list(x)
        if len(x) not in (1, n):
            raise ValueError(f"Give one '{what}' for all "
                             f"{'percentiles' if shared else 'names'}, or one for each.")
        return x * n if len(x) == 1 else x

    def paths(path):
        return each([path(x) for x in names], "name")

    for name in names:
        check_out_dir(events_path(name))
    none = [""] * n
    return dict(
        clim_file=[os.fspath(f) for f in each(clim_file, "clim_file")],
        pctile=each(pctile, "pctile"),
        coldSpells=[bool(c) for c in each(coldSpells, "coldSpells")],
        events=none if protoEvent or daily == "only" else (
            [events_path(names[0] + s) for s in suffix] if shared else paths(events_path)),
        daily=paths(daily_path) if daily in ("also", "only") else none,
        protoevents=paths(proto_path) if protoEvent else none,
        suffix=suffix)


def _core_args(an):
    return dict(clim_file=an["clim_file"], pctile=an["pctile"], coldSpells=an["coldSpells"],
                events_file=an["events"], daily_file=an["daily"],
                proto_file=an["protoevents"])


def _written(an):
    """Products written for each name (no events file when no events)."""
    if an["suffix"][0]:
        w = {f"events{s}": f for s, f in zip(an["suffix"], an["events"])}
        w.update(daily=an["daily"][0], protoevents=an["protoevents"][0])
        return [{k: f for k, f in w.items() if f and os.path.exists(f)}]
    return [{k: an[k][i] for k in ("events", "daily", "protoevents")
             if an[k][i] and os.path.exists(an[k][i])} for i in range(len(an["clim_file"]))]


def _finish(written, single, source, zarr_out, quiet):
    files = [f for w in written for f in w.values()]
    set_source(files, source)
    zarr_copies(files, zarr_out, quiet)
    for f in files:
        console_summary(f, quiet=quiet)
    return written[0] if single else written


def detect3(file_in, name, climatologyPeriod, var_name=None, lon_range=None,
            lat_range=None, time_range=None, depth=None, depth_range=None,
            maxPadLength=False, windowHalfWidth=5, pctile=90, smoothPercentile=True,
            smoothPercentileWidth=31, detrend=False, minDuration=5, minDuration2=None,
            joinAcrossGaps=True, maxGap=2, maxGap2=None, threshClim2=None,
            threshClim2_var_name=None, coldSpells=False, category=False,
            hemisphere="south", roundClm=4, roundRes=4, daily="none", slim=False,
            protoEvent=False, n_threads=None, compression=1, skip_bad_files=False,
            quiet=False, zarr_out=None, roundVal=4):
    """Climatology and event detection in one call (the primary entry point).

    Runs :func:`ts2clm3` then :func:`detect_event3` with the same ``name``
    stem, reading the input only once; see those functions for the parameters
    (``zarr_out`` copies every product written, the climatology included).

    ``pctile`` may be a list, to run several analyses from the one read, e.g.
    ``pctile=[90, 10], coldSpells=[False, True]``. With one ``name`` they share
    one climatology file and one per-day file, in which the values common to all
    are stored once (see the Notes of :func:`detect_event3`). With a list of
    names, one for each percentile, each has its own files.

    Returns
    -------
    dict or list of dict
        Paths written: ``"clim"`` plus those returned by :func:`detect_event3`;
        a list of these when ``name`` is a list.
    """
    daily = choose(daily, ("none", "also", "only"), "daily")
    names, single = _names(name)
    if len(names) not in (1, np.size(pctile)):
        raise ValueError("detect3() needs one 'pctile' for each 'name'.")
    if protoEvent and daily != "none":
        raise ValueError("Set only one of 'protoEvent' or 'daily' (\"also\"/\"only\"); "
                         "they are mutually exclusive.")
    if climatologyPeriod is None or len(climatologyPeriod) != 2:
        raise ValueError("climatologyPeriod must be a character vector of length 2.")
    if slim and daily == "none":
        raise ValueError("'slim' applies to the per-day file: set daily = \"also\" or \"only\".")
    if depth is not None and depth_range is not None:
        raise ValueError("Specify only one of 'depth' or 'depth_range', not both.")
    minDuration2 = minDuration if minDuration2 is None else minDuration2
    maxGap2 = maxGap if maxGap2 is None else maxGap2
    south = choose(hemisphere, ("south", "north"), "hemisphere") == "south"
    an = _analyses(names, [clim_path(n) for n in names], pctile, coldSpells, daily, protoEvent)
    check_zarr_out(zarr_out)
    lon_range, lat_range = pair(lon_range, "lon_range"), pair(lat_range, "lat_range")
    depth_range = pair(depth_range, "depth_range")
    time_range = None if time_range is None else date_strings(time_range)

    # A Zarr store is copied to a temporary NetCDF; the input is read once, for
    # the climatology and for every detection
    tmp_dir = os.path.dirname(os.path.abspath(an["clim_file"][0]))
    region = (lon_range, lat_range, time_range, depth, depth_range, quiet)
    source = file_in
    with ExitStack() as stack:
        file_in, vn, level = stack.enter_context(nc_input(file_in, tmp_dir, var_name, *region))
        files, multi = resolve_input(file_in)
        if multi and time_range is not None:
            raise ValueError("time_range applies to single-file input only.")
        thresh2, t2_vn = None, threshClim2_var_name
        if threshClim2 is not None:
            t2, t2_vn, _ = stack.enter_context(
                nc_input(threshClim2, tmp_dir, threshClim2_var_name, *region))
            thresh2 = _resolve_nc_input(t2, "threshClim2")
            if not multi and len(thresh2) > 1:
                raise ValueError("threshClim2 may only contain multiple files when file_in is "
                                 "also a directory or vector of files.")
        with quiet_core(quiet):
            _core.hw3_detect_all(
                files=files, multi=multi, var_name=vn or "",
                climatologyPeriod=date_strings(climatologyPeriod), lon_range=lon_range,
                lat_range=lat_range, time_range=time_range,
                depth=-1 if level is None else int(level), depth_range=depth_range,
                maxPadLength=int_or_zero(maxPadLength), windowHalfWidth=int(windowHalfWidth),
                smoothPercentile=bool(smoothPercentile),
                smoothPercentileWidth=int(smoothPercentileWidth),
                roundClm=int_or_zero(roundClm), detrend=bool(detrend), **_core_args(an),
                minDuration=int(minDuration), minDuration2=int(minDuration2),
                joinAcrossGaps=bool(joinAcrossGaps), maxGap=int(maxGap), maxGap2=int(maxGap2),
                roundRes=int(roundRes), category=bool(category), southHemisphere=south,
                threshClim2_files=thresh2, threshClim2_var_name=t2_vn or "", slim=bool(slim),
                n_threads=nthreads(n_threads), compression=compression_level(compression),
                skip_bad_files=bool(skip_bad_files), roundVal=int(roundVal))
    written = [{"clim": c, **w} for c, w in zip(dict.fromkeys(an["clim_file"]), _written(an))]
    return _finish(written, single, source, zarr_out, quiet)


def exceedance3(file_in, file_out, threshold, var_name=None, below=False, minDuration=5,
                joinAcrossGaps=True, maxGap=2, lon_range=None, lat_range=None,
                time_range=None, depth=None, roundRes=4, n_threads=None, compression=1,
                quiet=False):
    """Detect exceedances of a static threshold in gridded data.

    Parameters
    ----------
    file_in : str or path-like
        SST NetCDF file, or a Zarr store (see :func:`ts2clm3`).
    file_out : str or path-like
        Path of the events NetCDF to write.
    threshold : float
        Static threshold (same units as the data).
    below : bool
        Detect runs below the threshold instead of above.
    minDuration, joinAcrossGaps, maxGap, roundRes, n_threads, compression
        As in :func:`detect_event3`.
    var_name, lon_range, lat_range, time_range, depth
        As in :func:`ts2clm3`.
    quiet : bool
        Suppress the progress messages from the computation. Warnings are
        still shown.

    Returns
    -------
    str
        ``file_out``.
    """
    if threshold is None:
        raise ValueError("A threshold value must be provided.")
    level = compression_level(compression)
    file_in, file_out = os.fspath(file_in), os.fspath(file_out)
    lon_range, lat_range = pair(lon_range, "lon_range"), pair(lat_range, "lat_range")
    time_range = None if time_range is None else date_strings(time_range)
    source = file_in
    fd, clim_file = tempfile.mkstemp(suffix=".nc")
    os.close(fd)
    try:
        with nc_input(file_in, os.path.dirname(os.path.abspath(file_out)), var_name or None,
                      lon_range, lat_range, time_range, depth, None,
                      quiet) as (file_in, vn, depth), quiet_core(quiet):
            vn = vn or ""
            # A constant-value climatology (seas = thresh = threshold) reuses
            # the event detection machinery.
            _core.hw3_write_const_clim(
                file_in, clim_file, vn, float(threshold),
                lon_range=lon_range, lat_range=lat_range, time_range=time_range,
                depth=-1 if depth is None else int(depth))
            _core.hw3_detect_events(
                file_in, [clim_file], [file_out], vn, minDuration=int(minDuration),
                minDuration2=int(minDuration), joinAcrossGaps=bool(joinAcrossGaps),
                maxGap=int(maxGap), maxGap2=int(maxGap), coldSpells=[bool(below)],
                roundRes=int(roundRes), n_threads=nthreads(n_threads),
                compression=level, category=False,
                southHemisphere=True)
    finally:
        os.remove(clim_file)
    set_source([file_out], source)
    return file_out


ARRAY_OUTPUTS = ("event", "event_no", "intensity", "category")


def detect_event_array3(temp, seas, thresh, minDuration=5, joinAcrossGaps=True, maxGap=2,
                        coldSpells=False, roundRes=4,
                        outputs=("event", "intensity", "category"), n_threads=None,
                        roundVal=4):
    """Detect marine heatwaves (or cold-spells) day by day in arrays.

    The in-memory counterpart of :func:`detect_event3` with ``daily="only"``:
    the same detection, but on arrays instead of files, and with the
    climatology already matched to each day. It returns only per-day results,
    because event metrics such as duration or cumulative intensity need the
    whole event, which a short series (a forecast window, for example) may
    cut off.

    Parameters
    ----------
    temp : array_like
        Daily temperature, time on the **last** axis, any number of leading
        axes (pixels). The days must be consecutive, with no gaps. Missing
        days are NaN.
    seas, thresh : array_like
        Seasonal climatology and threshold for each day of ``temp``, same
        shape. Match them to the dates beforehand, for example from a
        :func:`ts2clm3` climatology by day of year.
    minDuration : int
        Minimum event duration (days).
    joinAcrossGaps : bool
        Join events separated by short gaps?
    maxGap : int
        Maximum gap (days) to join across.
    coldSpells : bool
        Detect cold-spells instead of heatwaves.
    roundRes : int
        Decimal places for ``intensity``.
    outputs : str or sequence of str
        Which results to return, in this order: any of ``"event"``,
        ``"event_no"``, ``"intensity"`` and ``"category"``.
    n_threads : int, optional
        Threads for the per-pixel computation; ``None`` uses the session
        default (see :func:`setHW3threads`). Use 1 when the calls themselves
        run in parallel, as with dask.
    roundVal : int
        Decimal places of the category limits (see :func:`category3`).

    Returns
    -------
    numpy.ndarray or tuple of numpy.ndarray
        One array per name in ``outputs`` (a single array when only one is
        requested), each with the shape of ``temp``:

        - ``event`` (bool): the day belongs to an event.
        - ``event_no`` (int32): the event's number within its pixel, counted
          from the start of this call (0 outside events). It is not an
          identifier across calls: the same event in two overlapping series
          can have different numbers.
        - ``intensity`` (float32): ``temp - seas`` on every day with data,
          rounded to ``roundRes``; NaN where either is missing.
        - ``category`` (int8): the daily Hobday et al. (2018) category, 1 (I
          Moderate) to 4 (IV Extreme), on event days beyond the threshold;
          0 on all other days, and where the category is undefined (see
          :func:`category3`).

        A pixel with no temperature or no ``seas`` at all gets ``False``,
        0, NaN and 0. Results are identical to the per-day file of
        :func:`detect_event3` for the same days and climatology.

    Notes
    -----
    Whether a day belongs to an event depends on the days around it, so
    events are cut off at both ends of the series: a run of exceedances that
    started before the first day is shorter here, and one that continues
    past the last day may not reach ``minDuration``. Prepend earlier days
    when that matters. ``intensity`` does not depend on the other days, and
    ``category`` only through event membership.

    With xarray, time as the core dimension:

    >>> xarray.apply_ufunc(detect_event_array3, temp, seas, thresh,
    ...                    input_core_dims=[["time"]] * 3,
    ...                    output_core_dims=[["time"]] * 3,
    ...                    kwargs={"n_threads": 1},
    ...                    dask="parallelized",
    ...                    output_dtypes=[bool, np.float32, np.int8])  # doctest: +SKIP
    """
    if isinstance(outputs, str):
        outputs = (outputs,)
    outputs = tuple(outputs)
    if not outputs or len(set(outputs)) != len(outputs) or not set(outputs) <= set(ARRAY_OUTPUTS):
        raise ValueError(f"'outputs' must name one or more of {', '.join(ARRAY_OUTPUTS)}, "
                         f"each at most once; got {outputs!r}.")
    result = _core.hw3_detect_events_array(
        np.asarray(temp), np.asarray(seas), np.asarray(thresh),
        minDuration=int(minDuration), joinAcrossGaps=bool(joinAcrossGaps), maxGap=int(maxGap),
        coldSpells=bool(coldSpells), roundRes=int(roundRes), n_threads=nthreads(n_threads),
        roundVal=int(roundVal), **{name: name in outputs for name in ARRAY_OUTPUTS})
    arrays = tuple(result[name] for name in outputs)
    return arrays[0] if len(arrays) == 1 else arrays


def _resolve_nc_input(path, arg_name: str) -> list[str]:
    if not is_multi(path) and os.path.isdir(path):
        return list_nc(path, f"{arg_name} directory")
    files = [os.fspath(path)] if not is_multi(path) else [os.fspath(p) for p in path]
    for f in files:
        if not os.path.exists(f):
            raise FileNotFoundError(f"{arg_name} file does not exist: {f}")
    return files
