#include "hw3_api.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <stdexcept>
#include "hw3_log.h"
#include "hw3_round.h"
#include "hw3_omp.h"
#include "event_detect.h"

namespace hw3 {

// printf-style message for std::runtime_error.
static std::string strf(const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return std::string(buf);
}

// Writer options for one call; the zlib level must be 0 (none) to 9
static WriteOpts write_opts(int compression, int n_threads) {
    if (compression < 0 || compression > 9)
        throw std::runtime_error(strf("compression must be an integer from 0 to 9, not %d",
                                      compression));
    WriteOpts wo;
    wo.compression = compression;
    wo.n_threads = n_threads;
    return wo;
}

int parse_date_to_jd(const std::string& s) {
    int y = std::atoi(s.substr(0, 4).c_str());
    int m = std::atoi(s.substr(5, 2).c_str());
    int d = std::atoi(s.substr(8, 2).c_str());
    return ymd_to_jd(y, m, d);
}

SubsetSpec make_subset(const std::vector<double>& lon_range,
                       const std::vector<double>& lat_range,
                       const std::vector<std::string>& time_range,
                       int depth,
                       const std::vector<double>& depth_range) {
    SubsetSpec ss;
    if (!lon_range.empty()) {
        ss.lon_min = lon_range[0]; ss.lon_max = lon_range[1];
    }
    if (!lat_range.empty()) {
        ss.lat_min = lat_range[0]; ss.lat_max = lat_range[1];
    }
    if (!time_range.empty()) {
        ss.time_min = parse_date_to_jd(time_range[0]);
        ss.time_max = parse_date_to_jd(time_range[1]);
    }
    // A legacy single-level `depth` index and a `depth_range` are mutually
    // exclusive.
    if (depth >= 0 && !depth_range.empty()) {
        throw std::runtime_error("Specify only one of 'depth' or 'depth_range', not both.");
    }
    if (!depth_range.empty()) {
        ss.depth_min = depth_range[0]; ss.depth_max = depth_range[1];
    } else {
        ss.depth_index = depth;
    }
    return ss;
}

// ---- SST reading ----

GridData read_sst(const std::string& file_in, std::string var_name,
                  const SubsetSpec& ss) {
    if (var_name.empty()) {
        var_name = detect_sst_variable(file_in);
    }
    return read_sst_netcdf(file_in, var_name, ss);
}

GridData read_sst_multi(const std::vector<std::string>& files,
                        std::string var_name, const SubsetSpec& ss,
                        bool skip_bad_files) {
    if (var_name.empty() && !skip_bad_files && !files.empty()) {
        var_name = detect_sst_variable(files[0]);
    }

    out() << "Reading " << files.size() << " files..." << std::endl;
    GridData gd = read_sst_multi_netcdf(files, var_name, ss, skip_bad_files);
    out() << "Merged: " << gd.nlon << " lon x " << gd.nlat << " lat x "
          << gd.ntime << " time" << std::endl;
    return gd;
}

// ---- Climatology ----

PixelClimResult pixel_clim(const std::vector<double>& temp,
                           const std::vector<int>& time_jd,
                           const std::string& clim_start,
                           const std::string& clim_end,
                           const ClimParams& p) {
    int cs = parse_date_to_jd(clim_start);
    int ce = parse_date_to_jd(clim_end);

    return compute_pixel_climatology(
        temp.data(), time_jd.data(), static_cast<int>(temp.size()), cs, ce,
        p.windowHalfWidth, p.pctile, p.smoothPercentile, p.smoothPercentileWidth,
        p.compute_var, p.maxPadLength, p.detrend
    );
}

// Climatology values on the grid of the data they were computed from:
// [npixels * 366], and as many thresholds as percentiles
struct ClimValues {
    std::vector<double> seas;
    std::vector<std::vector<double>> thresh;
};

// Shared helper: compute and write climatology from a pre-loaded GridData
static ClimValues compute_and_write_clim(GridData& gd,
                                         const std::vector<std::string>& files_out,
                                         const std::string& source_label,
                                         const std::string& cp0, const std::string& cp1,
                                         const ClimParams& p) {
    const bool one_file = files_out.size() == 1;
    if (p.pctile.empty() || (!one_file && files_out.size() != p.pctile.size())) {
        throw std::runtime_error("Give one output file, or one for each percentile.");
    }
    std::vector<double> sorted = p.pctile;
    std::sort(sorted.begin(), sorted.end());
    if (one_file && std::adjacent_find(sorted.begin(), sorted.end()) != sorted.end())
        throw std::runtime_error("The percentiles of one climatology file must differ.");
    WriteOpts wo = write_opts(p.compression, p.n_threads);
    int clim_start_jd = parse_date_to_jd(cp0);
    int clim_end_jd = parse_date_to_jd(cp1);
    int npixels = gd.nlon * gd.nlat * gd.ndepth;
    out() << "Grid: " << gd.nlon << " lon x " << gd.nlat << " lat";
    if (gd.ndepth > 1) out() << " x " << gd.ndepth << " depth";
    out() << " x " << gd.ntime << " time = " << npixels << " pixels" << std::endl;

    // Allocate output
    size_t grid_size = static_cast<size_t>(npixels) * 366;
    ClimValues cv;
    std::vector<double>& seas = cv.seas;
    std::vector<std::vector<double>>& thresh = cv.thresh;
    seas.resize(grid_size);
    thresh.assign(p.pctile.size(), std::vector<double>(grid_size));
    std::vector<double*> thresh_ptr;
    for (auto& th : thresh) thresh_ptr.push_back(th.data());
    std::vector<double> var_clim;
    if (p.compute_var) var_clim.resize(grid_size);

    out() << "Computing climatology with "
          << (p.n_threads > 0 ? p.n_threads : get_threads(npixels)) << " thread(s)..." << std::endl;

    compute_climatology_grid(
        gd.sst.data(), gd.time_days.data(),
        npixels, gd.ntime,
        clim_start_jd, clim_end_jd,
        p.windowHalfWidth, p.pctile,
        p.smoothPercentile, p.smoothPercentileWidth,
        p.compute_var, p.maxPadLength, p.detrend, p.n_threads,
        seas.data(), thresh_ptr,
        p.compute_var ? var_clim.data() : nullptr
    );

    // Round, with R's round() as heatwaveR's ts2clm(roundClm = )
    if (p.roundClm > 0) {
        for (size_t i = 0; i < grid_size; ++i) {
            seas[i] = r_round(seas[i], p.roundClm);
            for (auto& th : thresh) th[i] = r_round(th[i], p.roundClm);
            if (p.compute_var) var_clim[i] = r_round(var_clim[i], p.roundClm);
        }
    }

    for (size_t k = 0; k < files_out.size(); ++k) {
        out() << "Writing climatology to " << files_out[k] << "..." << std::endl;

        std::vector<const std::vector<double>*> th;
        std::vector<double> pct;
        for (size_t j = 0; j < thresh.size(); ++j) {
            if (!one_file && j != k) continue;
            th.push_back(&thresh[j]);
            pct.push_back(p.pctile[j]);
        }
        write_clim_netcdf(
            files_out[k], gd.lon, gd.lat, gd.nlon, gd.nlat,
            seas, th, var_clim, p.compute_var,
            source_label, cp0, cp1,
            pct, p.windowHalfWidth, p.smoothPercentileWidth,
            gd.temp_units, gd.ndepth, gd.depth, wo
        );
    }

    out() << "Done." << std::endl;
    return cv;
}

void compute_clim(const std::string& file_in, const std::vector<std::string>& files_out,
                  std::string var_name,
                  const std::string& clim_start, const std::string& clim_end,
                  const SubsetSpec& ss, const ClimParams& p) {
    if (var_name.empty()) var_name = detect_sst_variable(file_in);

    out() << "Reading SST data from " << file_in << "..." << std::endl;
    GridData gd = read_sst_netcdf(file_in, var_name, ss);

    compute_and_write_clim(gd, files_out, file_in, clim_start, clim_end, p);
}

void compute_clim_multi(const std::vector<std::string>& files,
                        const std::vector<std::string>& files_out, std::string var_name,
                        const std::string& clim_start, const std::string& clim_end,
                        const SubsetSpec& ss, const ClimParams& p,
                        bool skip_bad_files) {
    if (var_name.empty() && !skip_bad_files && !files.empty())
        var_name = detect_sst_variable(files[0]);

    out() << "Reading " << files.size() << " daily files..." << std::endl;
    GridData gd = read_sst_multi_netcdf(files, var_name, ss, skip_bad_files);

    std::string source_label = std::to_string(files.size()) + " daily files";
    compute_and_write_clim(gd, files_out, source_label, clim_start, clim_end, p);
}

void write_const_clim(const std::string& file_in, const std::string& clim_file,
                      std::string var_name, double threshold,
                      const SubsetSpec& ss) {
    if (var_name.empty()) var_name = detect_sst_variable(file_in);
    GridData gd = read_sst_netcdf(file_in, var_name, ss);

    int npixels = gd.nlon * gd.nlat;
    size_t grid_size = static_cast<size_t>(npixels) * 366;
    std::vector<double> seas(grid_size, threshold);
    std::vector<double> thresh(grid_size, threshold);

    write_clim_netcdf(clim_file, gd.lon, gd.lat, gd.nlon, gd.nlat,
                      seas, {&thresh}, {}, false,
                      file_in, "static", "static",
                      {}, 5, 31, gd.temp_units);
}

// ---- Event detection ----

// SubsetSpec spanning the climatology grid extent, plus an optional [jd0,jd1]
// time window (Julian Days) for the SST read. Depth-resolved climatology
// (ts2clm3(depth_range=...)) or a legacy single-level squeeze (ts2clm3(depth=k),
// recorded as a one-element cd.depth): match the SST read to the same depth(s)
// so detection stays consistent with the climatology it's compared against,
// with no separate depth argument needed.
static SubsetSpec clim_extent_subset(const ClimData& cd,
                                     const std::vector<int>& t_jd_range = {}) {
    SubsetSpec ss;
    ss.lon_min = *std::min_element(cd.lon.begin(), cd.lon.end());
    ss.lon_max = *std::max_element(cd.lon.begin(), cd.lon.end());
    ss.lat_min = *std::min_element(cd.lat.begin(), cd.lat.end());
    ss.lat_max = *std::max_element(cd.lat.begin(), cd.lat.end());
    if (!cd.depth.empty()) {
        ss.depth_min = *std::min_element(cd.depth.begin(), cd.depth.end());
        ss.depth_max = *std::max_element(cd.depth.begin(), cd.depth.end());
    }
    if (t_jd_range.size() == 2) {
        ss.time_min = std::min(t_jd_range[0], t_jd_range[1]);
        ss.time_max = std::max(t_jd_range[0], t_jd_range[1]);
    }
    return ss;
}

// The [jd0, jd1] time window of a SubsetSpec, or empty when it has none
static std::vector<int> time_window(const SubsetSpec& s) {
    if (std::isinf(s.time_min) && std::isinf(s.time_max)) return {};
    return {static_cast<int>(s.time_min), static_cast<int>(s.time_max)};
}

// The per-day products (daily series, proto-events) of the analyses of one
// call. The buffers are allocated once and reused: each analysis fills them,
// then write() stores them. With several analyses in one file, the variables
// that do not depend on the percentile (temp, seas, intensity) are computed
// and stored with the first only.
//
// Any combination of products is valid. The proto set carries the
// threshold/duration flags; the daily set carries intensity and the daily
// category. Both share temp/seas/thresh and the event flag/number (not in a
// slim daily file, which has intensity + category only). temp is written
// directly from gd.sst.
//
// Buffers are allocated uninitialised: detect_events_grid() sets every
// pixel's slice on its worker thread (std::vector would first zero-fill them
// on this thread, ~0.4 s for 80M cells).
class DailyProducts {
public:
    DailyProducts(const GridData& gd, const DetectParams& p,
                  const std::vector<Analysis>& analyses, const std::string& source_label)
        : gd_(gd), p_(p), an_(analyses), source_(source_label),
          proto_(!analyses[0].proto_file.empty()), series_(!analyses[0].daily_file.empty()),
          one_file_(analyses.size() > 1 &&
                    analyses[0].proto_file == analyses[1].proto_file &&
                    analyses[0].daily_file == analyses[1].daily_file) {
        n_ = static_cast<size_t>(gd.nlon) * gd.nlat * gd.ndepth * gd.ntime;
        if (proto_ || (series_ && !p.slim)) {
            seas_.reset(new float[n_]); thresh_.reset(new float[n_]);
            ev_.reset(new signed char[n_]); eno_.reset(new int[n_]);
        }
        if (proto_) {
            tc_.reset(new signed char[n_]); dc_.reset(new signed char[n_]);
        }
        if (series_) {
            int_.reset(new float[n_]); cat_.reset(new signed char[n_]);
        }
    }

    // The buffers for detection of analysis k to fill; null when none
    DailyBuffers* buffers(size_t k) {
        if (!proto_ && !series_) return nullptr;
        const bool shared = k == 0 || !one_file_;
        b_ = DailyBuffers();
        b_.seas = shared ? seas_.get() : nullptr;
        b_.intensity = shared ? int_.get() : nullptr;
        b_.thresh = thresh_.get();
        b_.threshCriterion = tc_.get();
        b_.durationCriterion = dc_.get();
        b_.event = ev_.get();
        b_.event_no = eno_.get();
        b_.category = cat_.get();
        return &b_;
    }

    // Stores what detection of analysis k put in the buffers (also when there
    // were no events). `pctile` is the percentile of every analysis.
    void write(size_t k, const std::vector<double>& pctile) {
        const bool shared = k == 0 || !one_file_;
        if (series_ && shared) decimals_ = pack_floats(int_.get(), n_, p_.n_threads);
        if (proto_) {
            DailyArrays a = arrays();
            a.threshCriterion = tc_.get();
            a.durationCriterion = dc_.get();
            out() << "Writing per-day proto-event series to " << an_[k].proto_file << "..."
                  << std::endl;
            store(an_[k].proto_file, "protoevents", a, k, shared, pctile);
        }
        if (series_) {
            DailyArrays a = p_.slim ? DailyArrays() : arrays();
            a.intensity = int_.get();
            a.intensity_decimals = decimals_;
            a.category = cat_.get();
            out() << "Writing per-day series" << (p_.slim ? " (slim)" : "") << " to "
                  << an_[k].daily_file << "..." << std::endl;
            store(an_[k].daily_file, "daily", a, k, shared, pctile);
        }
    }

private:
    DailyArrays arrays() const {
        DailyArrays a;
        a.temp = gd_.sst.data();
        a.seas = seas_.get();
        a.thresh = thresh_.get();
        a.event = ev_.get();
        a.event_no = eno_.get();
        return a;
    }

    void store(const std::string& file, const std::string& product, const DailyArrays& a,
               size_t k, bool shared, const std::vector<double>& pctile) {
        WriteOpts wo = write_opts(p_.compression, p_.n_threads);
        if (shared) {   // the first of this file
            std::vector<double> pct;
            std::vector<bool> cold;
            for (size_t i = 0; i < an_.size(); ++i) {
                if (!one_file_ && i != k) continue;
                pct.push_back(pctile[i]);
                cold.push_back(an_[i].coldSpells);
            }
            create_daily_netcdf(file, gd_.lon, gd_.lat, gd_.nlon, gd_.nlat, gd_.ntime,
                                gd_.time_days, a, pct, cold, product, source_,
                                an_[k].clim_file, p_.minDuration, p_.maxGap,
                                p_.southHemisphere, gd_.temp_units, gd_.ndepth, gd_.depth, wo);
        }
        write_daily_data(file, a, one_file_ ? pctile_suffix(pctile[k]) : "", shared, wo);
        out() << "Done." << std::endl;
    }

    const GridData& gd_;
    const DetectParams& p_;
    const std::vector<Analysis>& an_;
    std::string source_;
    bool proto_, series_, one_file_;
    size_t n_ = 0;
    int decimals_ = -1;
    DailyBuffers b_;
    std::unique_ptr<float[]> seas_, thresh_, int_;
    std::unique_ptr<signed char[]> tc_, dc_, ev_, cat_;
    std::unique_ptr<int[]> eno_;
};

// The grid of the SST must be that of the climatology and of threshClim2
static void check_grids(const GridData& gd, const ClimData& cd, const GridData* thresh2_gd) {
    if (gd.nlon != cd.nlon || gd.nlat != cd.nlat || gd.ndepth != cd.ndepth) {
        throw std::runtime_error(strf(
            "Grid mismatch: SST is %d x %d x %d depth but climatology is %d x %d x %d depth",
            gd.nlon, gd.nlat, gd.ndepth, cd.nlon, cd.nlat, cd.ndepth));
    }
    if (thresh2_gd != nullptr) {
        if (gd.nlon != thresh2_gd->nlon || gd.nlat != thresh2_gd->nlat ||
            gd.ntime != thresh2_gd->ntime) {
            throw std::runtime_error(strf(
                "Grid mismatch: SST is %d x %d x %d but threshClim2 is %d x %d x %d",
                gd.nlon, gd.nlat, gd.ntime,
                thresh2_gd->nlon, thresh2_gd->nlat, thresh2_gd->ntime));
        }
        for (int t = 0; t < gd.ntime; ++t) {
            if (gd.time_days[t] != thresh2_gd->time_days[t]) {
                throw std::runtime_error(strf(
                    "Time mismatch between SST and threshClim2 at time index %d", t + 1));
            }
        }
    }
}

// Climatology of one analysis: [npixels * 366], on the grid of the SST
struct AnalysisClim {
    const double* seas;
    const double* thresh;
    double pctile;
};

// Detect the events of one analysis and write its event table (unless its
// path is empty); the per-day buffers, if any, are filled for the caller.
static void detect_and_write_events(GridData& gd, const AnalysisClim& clim,
                                    const GridData* thresh2_gd,
                                    const std::string& source_label,
                                    const DetectParams& p, const Analysis& a,
                                    DailyBuffers* daily) {
    const std::string &events_file = a.events_file, &clim_file = a.clim_file;
    WriteOpts wo = write_opts(p.compression, p.n_threads);
    int npixels = gd.nlon * gd.nlat * gd.ndepth;
    out() << "Grid: " << gd.nlon << " lon x " << gd.nlat << " lat";
    if (gd.ndepth > 1) out() << " x " << gd.ndepth << " depth";
    out() << " x " << gd.ntime << " time = " << npixels << " pixels" << std::endl;

    std::vector<double> event_lon, event_lat, event_depth;
    std::vector<int> pixel_idx;
    std::vector<EventResult> all_events;
    std::vector<int> ds, dp, de;

    out() << "Detecting events with "
          << (p.n_threads > 0 ? p.n_threads : get_threads(npixels)) << " thread(s)..." << std::endl;

    detect_events_grid(
        gd.sst.data(),
        thresh2_gd ? thresh2_gd->sst.data() : nullptr,
        clim.seas, clim.thresh,
        gd.time_days.data(), npixels, gd.ntime,
        p.minDuration, p.minDuration2,
        p.joinAcrossGaps, p.maxGap, p.maxGap2,
        p.coldSpells, p.roundRes, p.roundVal, p.n_threads,
        p.category, p.southHemisphere,
        event_lon, event_lat, pixel_idx, all_events,
        ds, dp, de,
        gd.lon, gd.lat, gd.nlon, gd.nlat,
        daily,
        gd.ndepth, gd.depth, &event_depth
    );

    out() << "Found " << all_events.size() << " events across "
          << npixels << " pixels" << std::endl;

    // Event-metrics table.
    if (!events_file.empty()) {
        if (all_events.empty()) {
            out() << "No events detected. Skipping event output." << std::endl;
        } else {
            int ref_jd = gd.time_days[0];
            std::vector<int> ds_rel(ds.size()), dp_rel(dp.size()), de_rel(de.size());
            for (size_t i = 0; i < ds.size(); ++i) {
                ds_rel[i] = ds[i] - ref_jd;
                dp_rel[i] = dp[i] - ref_jd;
                de_rel[i] = de[i] - ref_jd;
            }
            out() << "Writing events to " << events_file << "..." << std::endl;
            write_event_netcdf(
                events_file, event_lon, event_lat, pixel_idx, all_events,
                ds_rel, dp_rel, de_rel, ref_jd,
                source_label, clim_file,
                p.minDuration, p.maxGap, p.coldSpells,
                p.southHemisphere, gd.temp_units, event_depth, wo, clim.pctile
            );
            out() << "Done." << std::endl;
        }
    }
}

// The climatology of every analysis, checked before any SST is read
static std::vector<ClimData> read_climatologies(const std::vector<Analysis>& analyses,
                                                const SubsetSpec& region = SubsetSpec()) {
    if (analyses.empty()) throw std::runtime_error("No analysis to run.");
    std::vector<ClimData> cds;
    for (const auto& a : analyses) {
        out() << "Reading climatology from " << a.clim_file << "..." << std::endl;
        cds.push_back(read_clim_netcdf(a.clim_file, region, a.pctile));
        const ClimData &c = cds.back(), &c0 = cds.front();
        if (c.lon != c0.lon || c.lat != c0.lat || c.depth != c0.depth)
            throw std::runtime_error("The climatologies of one call must share a grid: " +
                                     a.clim_file + " differs from " + analyses[0].clim_file + ".");
    }
    return cds;
}

static void run_analyses(GridData& gd, const std::vector<AnalysisClim>& clims,
                         const GridData* thresh2_gd, const std::string& source_label,
                         const DetectParams& p, const std::vector<Analysis>& analyses) {
    std::vector<double> pctile;
    for (const auto& c : clims) pctile.push_back(c.pctile);
    DailyProducts daily(gd, p, analyses, source_label);
    for (size_t k = 0; k < analyses.size(); ++k) {
        if (analyses.size() > 1)
            out() << "Analysis " << k + 1 << " of " << analyses.size() << std::endl;
        DetectParams q = p;
        q.coldSpells = analyses[k].coldSpells;
        detect_and_write_events(gd, clims[k], thresh2_gd, source_label, q, analyses[k],
                                daily.buffers(k));
        daily.write(k, pctile);
    }
}

// SST or threshClim2: one file, or several daily files when `multi`
static GridData read_grid(const std::vector<std::string>& files, bool multi,
                          std::string var_name, const SubsetSpec& ss, bool skip_bad_files,
                          const std::string& what) {
    if (!multi) {
        if (var_name.empty()) var_name = detect_sst_variable(files[0]);
        out() << "Reading " << what << " from " << files[0] << "..." << std::endl;
        return read_sst_netcdf(files[0], var_name, ss);
    }
    if (var_name.empty() && !skip_bad_files && !files.empty())
        var_name = detect_sst_variable(files[0]);
    out() << "Reading " << what << " from " << files.size() << " daily files..." << std::endl;
    return read_sst_multi_netcdf(files, var_name, ss, skip_bad_files);
}

static std::unique_ptr<GridData> read_thresh2(const std::vector<std::string>& files, bool multi,
                                              const std::string& var_name, const SubsetSpec& ss,
                                              bool skip_bad_files) {
    if (files.empty()) return nullptr;
    return std::unique_ptr<GridData>(new GridData(
        read_grid(files, multi, var_name, ss, skip_bad_files, "secondary threshold")));
}

static std::string source_label(const std::vector<std::string>& files, bool multi) {
    return multi ? std::to_string(files.size()) + " daily files" : files[0];
}

static void detect_files(const std::vector<std::string>& files, bool multi,
                         const std::vector<Analysis>& analyses, const std::string& var_name,
                         const DetectParams& p,
                         const std::vector<std::string>& threshClim2_files,
                         const std::string& threshClim2_var_name,
                         bool skip_bad_files, const SubsetSpec& region) {
    std::vector<ClimData> cds = read_climatologies(analyses, region);
    SubsetSpec ss = clim_extent_subset(cds[0], time_window(region));
    GridData gd = read_grid(files, multi, var_name, ss, skip_bad_files, "SST data");
    auto thresh2_gd = read_thresh2(threshClim2_files, multi, threshClim2_var_name, ss,
                                   skip_bad_files);
    check_grids(gd, cds[0], thresh2_gd.get());
    std::vector<AnalysisClim> clims;
    for (const auto& cd : cds) clims.push_back({cd.seas.data(), cd.thresh.data(), cd.pctile});
    run_analyses(gd, clims, thresh2_gd.get(), source_label(files, multi), p, analyses);
}

void detect_events(const std::string& file_in, const std::vector<Analysis>& analyses,
                   std::string var_name, const DetectParams& p,
                   const std::string& threshClim2_file,
                   const std::string& threshClim2_var_name,
                   const SubsetSpec& region) {
    std::vector<std::string> thresh2;
    if (!threshClim2_file.empty()) thresh2.push_back(threshClim2_file);
    detect_files({file_in}, false, analyses, var_name, p, thresh2, threshClim2_var_name,
                 false, region);
}

void detect_events_multi(const std::vector<std::string>& files,
                         const std::vector<Analysis>& analyses, std::string var_name,
                         const DetectParams& p,
                         const std::vector<std::string>& threshClim2_files,
                         const std::string& threshClim2_var_name,
                         bool skip_bad_files,
                         const SubsetSpec& region) {
    detect_files(files, true, analyses, var_name, p, threshClim2_files, threshClim2_var_name,
                 skip_bad_files, region);
}

void detect_all(const std::vector<std::string>& files, bool multi, std::string var_name,
                const std::string& clim_start, const std::string& clim_end,
                const SubsetSpec& ss, ClimParams cp, const DetectParams& p,
                const std::vector<Analysis>& analyses,
                const std::vector<std::string>& threshClim2_files,
                const std::string& threshClim2_var_name, bool skip_bad_files) {
    std::vector<std::string> clim_files;
    cp.pctile.clear();
    for (const auto& a : analyses) {
        // Analyses of one name share a climatology file
        if (clim_files.empty() || a.clim_file != clim_files.back())
            clim_files.push_back(a.clim_file);
        cp.pctile.push_back(a.pctile);
    }
    GridData gd = read_grid(files, multi, var_name, ss, skip_bad_files, "SST data");
    std::string label = source_label(files, multi);
    ClimValues cv = compute_and_write_clim(gd, clim_files, label, clim_start, clim_end, cp);

    // Detection uses the climatology in memory: the file holds the same values
    std::vector<AnalysisClim> clims;
    for (size_t k = 0; k < analyses.size(); ++k)
        clims.push_back({cv.seas.data(), cv.thresh[k].data(), cp.pctile[k]});
    ClimData cd;   // the grid only
    cd.lon = gd.lon;
    cd.lat = gd.lat;
    cd.nlon = gd.nlon;
    cd.nlat = gd.nlat;
    cd.ndoy = 366;
    cd.ndepth = gd.ndepth;
    cd.depth = gd.depth;
    auto thresh2_gd = read_thresh2(threshClim2_files, multi, threshClim2_var_name,
                                   clim_extent_subset(cd, time_window(ss)), skip_bad_files);
    check_grids(gd, cd, thresh2_gd.get());
    run_analyses(gd, clims, thresh2_gd.get(), label, p, analyses);
}

// ---- Per-day detection on arrays ----

void detect_events_array(const double* temp, const double* seas, const double* thresh,
                         int npixels, int ntime, const DetectParams& p,
                         const ArrayDetectOutputs& out) {
    if (p.minDuration < 1) throw std::runtime_error("minDuration must be at least 1.");
    if (p.maxGap < 0) throw std::runtime_error("maxGap must not be negative.");
    DailyBuffers buffers;
    buffers.event = out.event;
    buffers.event_no = out.event_no;
    buffers.intensity = out.intensity;
    buffers.category = out.category;
    detect_events_array_grid(temp, seas, thresh, npixels, ntime,
                             p.minDuration, p.joinAcrossGaps, p.maxGap,
                             p.coldSpells, p.roundRes, p.roundVal, p.n_threads, buffers);
}

// ---- Daily categories for a date window ----

// Core of the daily-category computation: given an already-read SST window
// (GridData), climatology, and events, return the full per-pixel per-day grid
// for the window. Event membership (event / event_no) is read from the events
// file -- no detection is re-run, so events that began before the window are
// still recognised. Mirrors the columns of the detect_event3 daily ("also")
// product: temp, seas, thresh, intensity for every day; event/event_no from the
// event ranges; and the Hobday (2018) category on event-member exceedance days
// (NA otherwise). Cold-spells additionally get category 5 (ice) where the
// threshold falls below ice_thresh.
static DailyCatResult daily_cat_core(const GridData& gd, const ClimData& cd,
                                     const EventData& ed,
                                     bool coldSpells, double ice_thresh, int roundRes,
                                     int roundVal) {
    if (gd.nlon != cd.nlon || gd.nlat != cd.nlat || gd.ndepth != cd.ndepth) {
        throw std::runtime_error(strf(
            "Grid mismatch: SST is %d x %d x %d depth but climatology is %d x %d x %d depth",
            gd.nlon, gd.nlat, gd.ndepth, cd.nlon, cd.nlat, cd.ndepth));
    }
    bool has_depth = (gd.ndepth > 1) && !gd.depth.empty();
    int npixels = gd.nlon * gd.nlat * gd.ndepth;

    // Per-pixel event ranges in absolute Julian Days.
    struct Ev { int ds; int de; int no; };
    std::vector<std::vector<Ev>> by_pixel(npixels);
    for (int i = 0; i < ed.nevents; ++i) {
        int px = ed.pixel_index[i];
        if (px < 0 || px >= npixels) continue;
        by_pixel[px].push_back({ ed.ref_date_jd + ed.date_start[i],
                                 ed.ref_date_jd + ed.date_end[i],
                                 ed.event_no[i] });
    }

    auto rnd = [&](double v) { return (roundRes > 0) ? r_round(v, roundRes) : v; };

    // Full daily grid: every pixel x every day in the window.
    size_t nrow = static_cast<size_t>(npixels) * gd.ntime;
    DailyCatResult res;
    res.has_depth = has_depth;
    res.jd.resize(nrow); res.event_no.resize(nrow); res.category.resize(nrow);
    res.lon.resize(nrow); res.lat.resize(nrow); res.temp.resize(nrow);
    res.seas.resize(nrow); res.thresh.resize(nrow); res.intensity.resize(nrow);
    res.event.resize(nrow);
    res.depth.resize(has_depth ? nrow : 0);

    size_t r = 0;
    for (int px = 0; px < npixels; ++px) {
        const auto& evs = by_pixel[px];
        int idepth = px % gd.ndepth;
        int lonlat0 = px / gd.ndepth;
        int ilon = lonlat0 / gd.nlat, ilat = lonlat0 % gd.nlat;
        double plon = gd.lon[ilon], plat = gd.lat[ilat];
        double pdepth = has_depth ? gd.depth[idepth] : NA_DOUBLE;
        const double* temp = gd.sst.data() + static_cast<size_t>(px) * gd.ntime;
        const double* seas = cd.seas.data() + static_cast<size_t>(px) * 366;
        const double* thr  = cd.thresh.data() + static_cast<size_t>(px) * 366;
        CategoryLevels levels;
        category_levels(seas, thr, roundVal, coldSpells, levels);

        for (int t = 0; t < gd.ntime; ++t, ++r) {
            int jd = gd.time_days[t];
            res.jd[r]  = jd;
            res.lon[r] = plon;
            res.lat[r] = plat;
            if (has_depth) res.depth[r] = pdepth;

            double tv = temp[t];
            int doy = jd_to_doy_366(jd) - 1;
            bool clim_ok = (doy >= 0 && doy < 366);
            double s = clim_ok ? seas[doy] : NA_DOUBLE;
            double th = clim_ok ? thr[doy] : NA_DOUBLE;
            bool tv_ok = !is_na(tv);
            bool s_ok  = clim_ok && !is_na(s);
            bool th_ok = clim_ok && !is_na(th);

            res.temp[r]      = tv_ok ? tv : NA_DOUBLE;
            res.seas[r]      = s_ok  ? s  : NA_DOUBLE;
            res.thresh[r]    = th_ok ? th : NA_DOUBLE;
            res.intensity[r] = (tv_ok && s_ok) ? rnd(tv - s) : NA_DOUBLE;

            // Event membership from the full-record events file.
            int eno = 0;
            for (const auto& e : evs) {
                if (jd >= e.ds && jd <= e.de) { eno = e.no; break; }
            }
            res.event[r]    = (eno != 0);
            res.event_no[r] = (eno != 0) ? eno : NA_INT;

            // Category on event days, by the rule of the daily product; for
            // cold-spells, every event day whose threshold is below ice_thresh
            // is ice (5), as heatwaveR's MCSice, with or without a category.
            int cat = NA_INT;
            if (eno != 0) {
                int c = daily_category(tv, doy + 1, levels, coldSpells);
                if (c > 0) cat = c;
                if (coldSpells && th_ok && th < ice_thresh) cat = 5;
            }
            res.category[r] = cat;
        }
    }
    return res;
}

// The climatology for an events file: with several thresholds, the one the
// events were detected with
static ClimData read_clim_for(const std::string& clim_file, const EventData& ed) {
    const bool several = clim_thresholds(clim_file).size() > 1;
    return read_clim_netcdf(clim_file, SubsetSpec(), several ? ed.pctile : NA_DOUBLE);
}

// Direction for category_daily(): the events file's record, else the caller's
static bool daily_direction(const EventData& ed, int coldSpells) {
    if (ed.coldSpells < 0) return coldSpells == 1;
    if (coldSpells >= 0 && coldSpells != ed.coldSpells)
        hw3::err() << "Warning: coldSpells is ignored, because the events file records that its "
                      "events are " << (ed.coldSpells ? "cold-spells" : "heatwaves") << std::endl;
    return ed.coldSpells == 1;
}

// Daily marine-heatwave / cold-spell categories for a date window, built from a
// single multi-time SST file + a heatwave3 climatology + a heatwave3 events
// file. Only the SST time-window is read (hyperslab); no detection is re-run.
DailyCatResult category_daily(const std::string& sst_file,
                              const std::string& clim_file,
                              const std::string& event_file,
                              const std::vector<int>& t_jd_range,
                              std::string var_name, int coldSpells,
                              double ice_thresh, int roundRes, int roundVal) {
    EventData ed = read_event_netcdf(event_file);
    ClimData cd = read_clim_for(clim_file, ed);
    SubsetSpec ss = clim_extent_subset(cd, t_jd_range);
    if (var_name.empty()) var_name = detect_sst_variable(sst_file);
    GridData gd = read_sst_netcdf(sst_file, var_name, ss);
    return daily_cat_core(gd, cd, ed, daily_direction(ed, coldSpells), ice_thresh, roundRes, roundVal);
}

// As above, but reading the SST window from a vector of daily files (one time
// step each), e.g. daily-global OSTIA/GHRSST files for the requested window.
DailyCatResult category_daily_multi(const std::vector<std::string>& files,
                                    const std::string& clim_file,
                                    const std::string& event_file,
                                    const std::vector<int>& t_jd_range,
                                    std::string var_name, int coldSpells,
                                    double ice_thresh, int roundRes,
                                    bool skip_bad_files, int roundVal) {
    EventData ed = read_event_netcdf(event_file);
    ClimData cd = read_clim_for(clim_file, ed);
    SubsetSpec ss = clim_extent_subset(cd, t_jd_range);
    if (var_name.empty() && !skip_bad_files && !files.empty())
        var_name = detect_sst_variable(files[0]);
    GridData gd = read_sst_multi_netcdf(files, var_name, ss, skip_bad_files);
    return daily_cat_core(gd, cd, ed, daily_direction(ed, coldSpells), ice_thresh, roundRes, roundVal);
}

// ---- Event-file summaries ----

// Whether an events file was written with categories. write_event_netcdf()
// always defines the variables, all 0 without them; with them every event has
// a season, even one that has no category.
static bool has_categories(const EventData& ed) {
    auto set = [](const std::vector<int>& v) {
        return std::any_of(v.begin(), v.end(), [](int x) { return x > 0; });
    };
    return set(ed.category) || set(ed.season);
}

CategoryResult category(const std::string& event_file,
                        const std::string& clim_file,
                        const std::vector<std::string>& sst_files,
                        std::string var_name, bool skip_bad_files,
                        const std::string& hemisphere, int roundVal, int coldSpells) {
    EventData ed = read_event_netcdf(event_file);
    bool southHemisphere = (hemisphere == "south");

    int n = ed.nevents;

    CategoryResult res;
    res.category.assign(n, 0);
    res.p_moderate.assign(n, NA_DOUBLE);
    res.p_strong.assign(n, NA_DOUBLE);
    res.p_severe.assign(n, NA_DOUBLE);
    res.p_extreme.assign(n, NA_DOUBLE);
    res.season.assign(n, 0);
    res.peak_jd.assign(n, 0);

    for (int i = 0; i < n; ++i) res.peak_jd[i] = ed.ref_date_jd + ed.date_peak[i];

    if (has_categories(ed)) {
        // Use pre-computed category data from event file
        for (int i = 0; i < n; ++i) {
            int cat = ed.category[i];
            if (cat >= 1 && cat <= 4) res.category[i] = cat;
            res.p_moderate[i] = ed.p_moderate[i];
            res.p_strong[i] = ed.p_strong[i];
            res.p_severe[i] = ed.p_severe[i];
            res.p_extreme[i] = ed.p_extreme[i];
            int sea = ed.season[i];
            if (sea >= 1 && sea <= 4) res.season[i] = sea;
        }
    } else {
        // The percentages need each event day's temperature: read the SST
        // over the climatology grid.
        if (clim_file.empty() || sst_files.empty())
            throw std::runtime_error("Event file has no pre-computed categories; clim_file and "
                                     "sst_file are required to compute them.");
        // Heatwaves or cold-spells, as recorded by detection. Not guessed from
        // the sign of the intensities: one pixel with thresh on the wrong side
        // of seas can have events of the opposite sign.
        if (ed.coldSpells < 0 && coldSpells < 0)
            throw std::runtime_error("The event file does not record whether its events are "
                                     "heatwaves or cold-spells: set coldSpells.");
        if (ed.coldSpells >= 0 && coldSpells >= 0 && ed.coldSpells != coldSpells)
            throw std::runtime_error(std::string("The event file records that its events are ") +
                                     (ed.coldSpells ? "cold-spells" : "heatwaves") +
                                     ", which contradicts coldSpells.");
        const bool cold = (ed.coldSpells >= 0 ? ed.coldSpells : coldSpells) != 0;
        ClimData cd = read_clim_for(clim_file, ed);
        SubsetSpec ss = clim_extent_subset(cd);
        GridData gd;
        if (sst_files.size() == 1) {
            if (var_name.empty()) var_name = detect_sst_variable(sst_files[0]);
            gd = read_sst_netcdf(sst_files[0], var_name, ss);
        } else {
            if (var_name.empty() && !skip_bad_files) var_name = detect_sst_variable(sst_files[0]);
            gd = read_sst_multi_netcdf(sst_files, var_name, ss, skip_bad_files);
        }
        if (gd.nlon != cd.nlon || gd.nlat != cd.nlat || gd.ndepth != cd.ndepth) {
            throw std::runtime_error(strf(
                "Grid mismatch: SST is %d x %d x %d depth but climatology is %d x %d x %d depth",
                gd.nlon, gd.nlat, gd.ndepth, cd.nlon, cd.nlat, cd.ndepth));
        }
        const int npixels = gd.nlon * gd.nlat * gd.ndepth;

        // Events grouped by pixel, so each pixel's levels are computed once
        std::vector<int> order(n);
        for (int i = 0; i < n; ++i) order[i] = i;
        std::stable_sort(order.begin(), order.end(),
                         [&](int x, int y) { return ed.pixel_index[x] < ed.pixel_index[y]; });

        CategoryLevels levels;
        int levels_px = -1;
        std::vector<double> temp;
        std::vector<int> doy;
        for (int i : order) {
            int px = ed.pixel_index[i];
            if (px < 0 || px >= npixels) continue;
            if (px != levels_px) {
                category_levels(cd.seas.data() + static_cast<size_t>(px) * 366,
                                cd.thresh.data() + static_cast<size_t>(px) * 366,
                                roundVal, cold, levels);
                levels_px = px;
            }
            // The event's days on a dense daily axis (missing days are NaN)
            int js = ed.ref_date_jd + ed.date_start[i];
            int je = ed.ref_date_jd + ed.date_end[i];
            temp.assign(je - js + 1, NA_DOUBLE);
            doy.resize(je - js + 1);
            for (int jd = js; jd <= je; ++jd) doy[jd - js] = jd_to_doy_366(jd);
            const double* series = gd.sst.data() + static_cast<size_t>(px) * gd.ntime;
            auto it = std::lower_bound(gd.time_days.begin(), gd.time_days.end(), js);
            for (; it != gd.time_days.end() && *it <= je; ++it)
                temp[*it - js] = series[it - gd.time_days.begin()];

            EventCategory ec = event_category(temp.data(), doy.data(), je - js + 1,
                                              ed.duration[i], levels, cold);
            res.category[i] = ec.category;
            res.p_moderate[i] = ec.p_moderate;
            res.p_strong[i] = ec.p_strong;
            res.p_severe[i] = ec.p_severe;
            res.p_extreme[i] = ec.p_extreme;

            // Season from peak month (codes: 1 Summer, 2 Fall, 3 Winter, 4 Spring)
            int y, m, d;
            jd_to_ymd(res.peak_jd[i], y, m, d);
            if (southHemisphere) {
                if (m == 12 || m <= 2)      res.season[i] = 1;
                else if (m >= 3 && m <= 5)  res.season[i] = 2;
                else if (m >= 6 && m <= 8)  res.season[i] = 3;
                else                        res.season[i] = 4;
            } else {
                if (m == 12 || m <= 2)      res.season[i] = 3;
                else if (m >= 3 && m <= 5)  res.season[i] = 4;
                else if (m >= 6 && m <= 8)  res.season[i] = 1;
                else                        res.season[i] = 2;
            }
        }
    }

    // Round lon/lat for display; i_max as heatwaveR (round(intensity_max, roundVal))
    res.event_no = ed.event_no;
    res.duration = ed.duration;
    res.lon.resize(n); res.lat.resize(n); res.intensity_max.resize(n);
    for (int i = 0; i < n; ++i) {
        res.lon[i] = r_round(ed.lon[i], roundVal);
        res.lat[i] = r_round(ed.lat[i], roundVal);
        res.intensity_max[i] = r_round(ed.intensity_max[i], roundVal);
    }
    return res;
}

BlockAverageResult block_average(const std::string& event_file) {
    EventData ed = read_event_netcdf(event_file);
    BlockAverageResult res;

    int n = ed.nevents;
    if (n == 0) return res;

    // Compute year from date_start for each event
    std::vector<int> year(n);
    for (int i = 0; i < n; ++i) {
        int jd = ed.ref_date_jd + ed.date_start[i];
        int y, m, d;
        jd_to_ymd(jd, y, m, d);
        year[i] = y;
    }

    // Group by (pixel_index, year) using a map
    struct BlockAccum {
        double lon, lat;
        int year;
        int count = 0;
        int duration_sum = 0;
        int duration_max = 0;
        double imean_sum = 0.0;
        double imax_sum = 0.0;
        double imax_max = -1e30;
        double icum_sum = 0.0;
    };
    std::map<std::pair<int,int>, BlockAccum> groups;

    for (int i = 0; i < n; ++i) {
        auto key = std::make_pair(ed.pixel_index[i], year[i]);
        auto& g = groups[key];
        if (g.count == 0) {
            g.lon = ed.lon[i];
            g.lat = ed.lat[i];
            g.year = year[i];
        }
        g.count++;
        g.duration_sum += ed.duration[i];
        if (ed.duration[i] > g.duration_max) g.duration_max = ed.duration[i];
        g.imean_sum += ed.intensity_mean[i];
        g.imax_sum += ed.intensity_max[i];
        if (ed.intensity_max[i] > g.imax_max) g.imax_max = ed.intensity_max[i];
        g.icum_sum += ed.intensity_cumulative[i];
    }

    for (auto& [key, g] : groups) {
        res.lon.push_back(g.lon);
        res.lat.push_back(g.lat);
        res.year.push_back(g.year);
        res.count.push_back(g.count);
        res.duration_mean.push_back(static_cast<double>(g.duration_sum) / g.count);
        res.duration_max.push_back(g.duration_max);
        res.intensity_mean.push_back(g.imean_sum / g.count);
        res.intensity_max_mean.push_back(g.imax_sum / g.count);
        res.intensity_max_max.push_back(g.imax_max);
        res.intensity_cumulative_mean.push_back(g.icum_sum / g.count);
        res.total_days.push_back(g.duration_sum);
        res.total_icum.push_back(g.icum_sum);
    }
    return res;
}

MetricSummaryResult metric_summary(const std::string& event_file,
                                   const std::string& metric,
                                   const std::string& summary) {
    EventData ed = read_event_netcdf(event_file);
    MetricSummaryResult res;
    int n = ed.nevents;
    if (n == 0) return res;

    // Select the metric vector
    const std::vector<double>* vals = nullptr;
    const std::vector<int>* ivals = nullptr;
    if (metric == "intensity_max") vals = &ed.intensity_max;
    else if (metric == "intensity_mean") vals = &ed.intensity_mean;
    else if (metric == "intensity_var") vals = &ed.intensity_var;
    else if (metric == "intensity_cumulative") vals = &ed.intensity_cumulative;
    else if (metric == "intensity_mean_relThresh") vals = &ed.intensity_mean_relThresh;
    else if (metric == "intensity_max_relThresh") vals = &ed.intensity_max_relThresh;
    else if (metric == "intensity_var_relThresh") vals = &ed.intensity_var_relThresh;
    else if (metric == "intensity_cumulative_relThresh") vals = &ed.intensity_cumulative_relThresh;
    else if (metric == "intensity_mean_abs") vals = &ed.intensity_mean_abs;
    else if (metric == "intensity_max_abs") vals = &ed.intensity_max_abs;
    else if (metric == "intensity_var_abs") vals = &ed.intensity_var_abs;
    else if (metric == "intensity_cumulative_abs") vals = &ed.intensity_cumulative_abs;
    else if (metric == "rate_onset") vals = &ed.rate_onset;
    else if (metric == "rate_decline") vals = &ed.rate_decline;
    else if (metric == "duration") ivals = &ed.duration;
    else throw std::runtime_error("Unknown metric: " + metric);

    // Group by pixel_index and aggregate
    struct Accum { double lon, lat, sum; double mx, mn; int count; };
    std::map<int, Accum> groups;
    for (int i = 0; i < n; ++i) {
        double v = vals ? (*vals)[i] : static_cast<double>((*ivals)[i]);
        auto& g = groups[ed.pixel_index[i]];
        if (g.count == 0) {
            g.lon = ed.lon[i]; g.lat = ed.lat[i];
            g.sum = v; g.mx = v; g.mn = v; g.count = 1;
        } else {
            g.sum += v;
            if (v > g.mx) g.mx = v;
            if (v < g.mn) g.mn = v;
            g.count++;
        }
    }

    for (auto& [key, g] : groups) {
        res.lon.push_back(g.lon);
        res.lat.push_back(g.lat);
        if (summary == "mean") res.value.push_back(g.sum / g.count);
        else if (summary == "max") res.value.push_back(g.mx);
        else if (summary == "min") res.value.push_back(g.mn);
        else if (summary == "sum") res.value.push_back(g.sum);
        else if (summary == "count") res.value.push_back(static_cast<double>(g.count));
        else throw std::runtime_error("Unknown summary: " + summary);
    }
    return res;
}

} // namespace hw3
