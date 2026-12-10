"""Gridded climatology (port of R/ts2clm3.R)."""

from __future__ import annotations

import os

import numpy as np

from . import _core
from ._utils import (check_out_dir, clim_path, compression_level, date_strings, int_or_zero, nthreads, pair,
                     quiet_core, resolve_input)
from ._zarr import check_zarr_out, nc_input, set_source, zarr_copies
from .export import console_summary


def ts2clm3(file_in, name, climatologyPeriod, lon_range=None, lat_range=None,
            time_range=None, depth=None, depth_range=None, var_name=None,
            maxPadLength=False, windowHalfWidth=5, pctile=90, smoothPercentile=True,
            smoothPercentileWidth=31, var=False, detrend=False, roundClm=4,
            n_threads=None, compression=1, skip_bad_files=False, quiet=False,
            zarr_out=None):
    """Compute a gridded climatology and write it to ``<name>_clim.nc``.

    The gridded equivalent of ``heatwaveR::ts2clm()``: for every pixel, the
    seasonal climatology (``seas``) and percentile threshold (``thresh``) for
    each day-of-year (1 to 366).

    Parameters
    ----------
    file_in : str, path-like, or list of these
        A NetCDF file of daily SST, a directory of daily ``.nc``/``.nc4``
        files, a list of files, or a Zarr store (a local path or URL ending
        in ``.zarr``; needs ``pip install 'heatwave3[zarr]'``). From a Zarr
        store only the requested region is read, into a temporary NetCDF
        next to the output in the store's own packing; depth levels are
        ordered from the surface down, so ``depth=0`` is the surface.
    name : str, path-like, or list of these
        Output path stem; the climatology is written to ``<name>_clim.nc``.
        The directory must exist. For several percentiles (see ``pctile``),
        one name puts them all in one file, and a list with one name per
        percentile gives each its own file.
    climatologyPeriod : (start, end) dates
        Base period, e.g. ``("1982-01-01", "2011-12-31")``.
    lon_range, lat_range : (min, max), optional
        Spatial subset.
    time_range : (start, end) dates, optional
        Temporal subset (single-file input only).
    depth : int, optional
        Legacy single depth-level index (0-based); the depth axis is dropped.
    depth_range : (min, max), optional
        Keep the depth levels in this range (metres) as a real dimension.
        Mutually exclusive with ``depth``.
    var_name : str, optional
        SST variable name; auto-detected when ``None``.
    maxPadLength : int or False
        Maximum run of missing days to interpolate; ``False`` means 0.
    windowHalfWidth : int
        Half-width (days) of the window pooled around each day-of-year.
    pctile : float or list of float
        Threshold percentile (90 for heatwaves, 10 for cold-spells). May be
        a list, e.g. ``[90, 10]``: the data are then read, and the seasonal
        climatology computed, only once, so several percentiles take about
        as long as one. With one ``name``, the file holds one ``seas`` and a
        threshold for each percentile (``thresh_p90``, ``thresh_p10``), and
        :func:`detect_event3` needs its ``pctile`` argument to choose one.
    smoothPercentile : bool
        Smooth seas and thresh with a circular moving average?
    smoothPercentileWidth : int
        Width (days) of that moving average.
    var : bool
        Also compute the climatological variance.
    detrend : bool
        Remove a linear trend before computing the climatology.
    roundClm : int or False
        Decimal places for rounding; ``False`` means no rounding.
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

    Returns
    -------
    str or list of str
        Path of the written climatology file; a list when ``name`` is one.
    """
    if climatologyPeriod is None or len(climatologyPeriod) != 2:
        raise ValueError("climatologyPeriod must be a character vector of length 2.")
    if depth is not None and depth_range is not None:
        raise ValueError("Specify only one of 'depth' or 'depth_range', not both.")
    depth_range = pair(depth_range, "depth_range")

    single = isinstance(name, (str, os.PathLike))
    files_out = [clim_path(n) for n in ([name] if single else name)]
    pctiles = [float(p) for p in np.atleast_1d(pctile)]
    if not pctiles or len(files_out) not in (1, len(pctiles)):
        raise ValueError("Give one 'name' for all percentiles, or one for each.")
    if len(set(files_out)) != len(files_out):
        raise ValueError("Each percentile needs its own 'name'.")
    if len(files_out) == 1 and len(set(pctiles)) != len(pctiles):
        raise ValueError("The percentiles must differ.")
    for f in files_out:
        check_out_dir(f)
    check_zarr_out(zarr_out)
    lon_range, lat_range = pair(lon_range, "lon_range"), pair(lat_range, "lat_range")
    time_range = None if time_range is None else date_strings(time_range)

    source = file_in
    with nc_input(file_in, os.path.dirname(os.path.abspath(files_out[0])), var_name, lon_range,
                  lat_range, time_range, depth, depth_range, quiet) as (file_in, var_name, depth):
        files, multi = resolve_input(file_in)
        common = dict(
            file_out=files_out,
            var_name="" if var_name is None else var_name,
            climatologyPeriod=date_strings(climatologyPeriod),
            lon_range=lon_range,
            lat_range=lat_range,
            depth=-1 if depth is None else int(depth),
            depth_range=depth_range,
            maxPadLength=int_or_zero(maxPadLength),
            windowHalfWidth=int(windowHalfWidth),
            pctile=pctiles,
            smoothPercentile=bool(smoothPercentile),
            smoothPercentileWidth=int(smoothPercentileWidth),
            compute_var=bool(var),
            roundClm=int_or_zero(roundClm),
            n_threads=nthreads(n_threads),
            compression=compression_level(compression),
            detrend=bool(detrend),
        )
        with quiet_core(quiet):
            if multi:
                _core.hw3_compute_clim_multi(files, skip_bad_files=bool(skip_bad_files),
                                             **common)
            else:
                _core.hw3_compute_clim(files[0], time_range=time_range, **common)
    set_source(files_out, source)
    zarr_copies(files_out, zarr_out, quiet)

    for f in files_out:
        console_summary(f, quiet=quiet)
    return files_out[0] if single else files_out
