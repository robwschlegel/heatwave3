#include "netcdf_io.h"
#include "hw3_log.h"
#include "hw3_h5chunk.h"
#include "hw3_omp.h"
#include <netcdf.h>
#include <cstring>
#include <algorithm>
#include <map>
#include <cmath>
#include <stdexcept>
#include <sstream>
#include <regex>
#include <cctype>

namespace hw3 {

void nc_check(int status, const std::string& context) {
    if (status != NC_NOERR) {
        throw std::runtime_error("NetCDF error in " + context + ": " +
                                 nc_strerror(status));
    }
}

// Read a text attribute that may be NC_CHAR or NC_STRING
static bool nc_get_att_str(int ncid, int varid, const char* name, std::string& out) {
    nc_type atype;
    size_t alen;
    if (nc_inq_att(ncid, varid, name, &atype, &alen) != NC_NOERR) return false;

    if (atype == NC_STRING) {
        char* sp = nullptr;
        if (nc_get_att_string(ncid, varid, name, &sp) != NC_NOERR) return false;
        out = sp;
        nc_free_string(1, &sp);
    } else {
        std::vector<char> buf(alen + 1, 0);
        if (nc_get_att_text(ncid, varid, name, buf.data()) != NC_NOERR) return false;
        out = std::string(buf.data(), alen);
    }
    // Trim trailing nulls
    while (!out.empty() && out.back() == '\0') out.pop_back();
    return true;
}

// Write a text attribute, taking its length from the text (no trailing null)
static void nc_put_att_str(int ncid, int varid, const char* name, const char* value) {
    nc_put_att_text(ncid, varid, name, std::strlen(value), value);
}

// ---- Reading real-valued variables, whatever their storage type ----

// How packed values (scale_factor / add_offset) are decoded
enum class Unpack {
    CF,      // raw * scale_factor + add_offset, as other CF readers decode
             // (input data, so results match those of R and Python readers)
    DECIMAL  // raw / (1 / scale_factor) + add_offset when 1 / scale_factor is
             // an integer: exact for values rounded to that many decimals, as
             // heatwave3's products are (raw * 1e-4 is off by one ulp in ~30%
             // of values); otherwise as CF
};

// Reads variable `vid` (whole when `start` is null, else the hyperslab
// start/count; `n` values) into `out` as double, from any numeric storage
// type. Values equal to _FillValue (without one, the type's netCDF default
// fill, except for byte types) and NaN become NA; then scale_factor and
// add_offset are applied when present.
static void get_real(int ncid, int vid, const size_t* start, const size_t* count,
                     double* out, size_t n, Unpack mode, const std::string& what) {
    if (start) nc_check(nc_get_vara_double(ncid, vid, start, count, out), what);
    else nc_check(nc_get_var_double(ncid, vid, out), what);

    nc_type vt;
    nc_check(nc_inq_vartype(ncid, vid, &vt), what);
    double fill = 0;
    bool has_fill = nc_get_att_double(ncid, vid, "_FillValue", &fill) == NC_NOERR;
    if (!has_fill) {
        has_fill = true;
        switch (vt) {
        case NC_SHORT:  fill = NC_FILL_SHORT; break;
        case NC_USHORT: fill = NC_FILL_USHORT; break;
        case NC_INT:    fill = NC_FILL_INT; break;
        case NC_UINT:   fill = NC_FILL_UINT; break;
        case NC_INT64:  fill = static_cast<double>(NC_FILL_INT64); break;
        case NC_UINT64: fill = static_cast<double>(NC_FILL_UINT64); break;
        case NC_FLOAT:  fill = NC_FILL_FLOAT; break;
        case NC_DOUBLE: fill = NC_FILL_DOUBLE; break;
        default:        has_fill = false;   // NC_BYTE, NC_UBYTE
        }
    }
    double scale = 1.0, offset = 0.0;
    bool has_scale = nc_get_att_double(ncid, vid, "scale_factor", &scale) == NC_NOERR;
    bool has_offset = nc_get_att_double(ncid, vid, "add_offset", &offset) == NC_NOERR;
    double divisor = 0.0;   // > 0: decode by division
    if (mode == Unpack::DECIMAL && has_scale && scale > 0) {
        double inv = std::round(1.0 / scale);
        if (inv >= 1.0 && std::fabs(1.0 / scale - inv) <= 1e-9 * inv) divisor = inv;
    }

    for (size_t i = 0; i < n; ++i) {
        double v = out[i];
        if (std::isnan(v) || (has_fill && v == fill)) {
            out[i] = NA_DOUBLE;
        } else if (divisor > 0) {
            out[i] = v / divisor + offset;
        } else if (has_scale || has_offset) {
            out[i] = v * scale + offset;
        }
    }
}

// ---- CF time parsing ----

static int date_to_jd(int y, int m, int d) {
    // Julian Day Number from Gregorian calendar date
    int a = (14 - m) / 12;
    int yy = y + 4800 - a;
    int mm = m + 12 * a - 3;
    return d + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
}

static void jd_to_date(int jd, int& y, int& m, int& d) {
    int a = jd + 32044;
    int b = (4 * a + 3) / 146097;
    int c = a - (146097 * b) / 4;
    int dd = (4 * c + 3) / 1461;
    int e = c - (1461 * dd) / 4;
    int mm = (5 * e + 2) / 153;
    d = e - (153 * mm + 2) / 5 + 1;
    m = mm + 3 - 12 * (mm / 10);
    y = 100 * b + dd - 4800 + mm / 10;
}

void parse_cf_time(const std::string& units,
                   const std::string& calendar,
                   const std::vector<double>& time_raw,
                   std::vector<int>& julian_days) {
    std::string cal = calendar;
    std::transform(cal.begin(), cal.end(), cal.begin(), ::tolower);
    if (cal.empty()) cal = "proleptic_gregorian";
    if (cal != "gregorian" && cal != "standard" && cal != "proleptic_gregorian") {
        throw std::runtime_error(
            "Unsupported CF calendar '" + calendar + "'. heatwave3 currently "
            "supports only gregorian, standard, and proleptic_gregorian calendars."
        );
    }

    // Parse "seconds since YYYY-MM-DD" or "days since YYYY-MM-DD" etc.
    std::regex re(R"((seconds|minutes|hours|days)\s+since\s+(\d{4})-(\d{1,2})-(\d{1,2}))");
    std::smatch match;
    if (!std::regex_search(units, match, re)) {
        throw std::runtime_error("Cannot parse CF time units: " + units);
    }

    std::string unit_type = match[1].str();
    int ref_y = std::stoi(match[2].str());
    int ref_m = std::stoi(match[3].str());
    int ref_d = std::stoi(match[4].str());
    int ref_jd = date_to_jd(ref_y, ref_m, ref_d);

    double scale = 1.0;
    if (unit_type == "seconds") scale = 1.0 / 86400.0;
    else if (unit_type == "minutes") scale = 1.0 / 1440.0;
    else if (unit_type == "hours") scale = 1.0 / 24.0;
    else if (unit_type == "days") scale = 1.0;

    julian_days.resize(time_raw.size());
    for (size_t i = 0; i < time_raw.size(); ++i) {
        // Map each timestamp to the calendar day that contains it (days since
        // the reference midnight), i.e. floor, matching heatwaveR's as.Date()
        // truncation. This keeps noon-stamped daily products (OSTIA/GHRSST,
        // stamped at 12:00:00) on the correct day rather than rounding them
        // forward. The small epsilon absorbs floating-point error at midnight.
        julian_days[i] = ref_jd + static_cast<int>(std::floor(time_raw[i] * scale + 1e-6));
    }
}

// ---- Variable detection ----

std::string detect_sst_variable(const std::string& file_in) {
    int ncid;
    nc_check(nc_open(file_in.c_str(), NC_NOWRITE, &ncid), "open " + file_in);

    int nvars;
    nc_check(nc_inq_nvars(ncid, &nvars), "inq nvars");

    // Priority list of standard names / variable names
    const std::vector<std::string> sst_names = {
        "analysed_sst", "sst", "SST", "sea_surface_temperature",
        "temperature", "temp", "thetao", "tos", "t_an", "sst_mean"
    };
    const std::vector<std::string> sst_standard_names = {
        "sea_surface_temperature",
        "sea_surface_foundation_temperature",
        "sea_surface_skin_temperature",
        "sea_water_temperature"
    };

    std::string found_name;

    for (int v = 0; v < nvars; ++v) {
        char vname[NC_MAX_NAME + 1];
        nc_check(nc_inq_varname(ncid, v, vname), "inq varname");

        // Check standard_name attribute
        std::string sn;
        if (nc_get_att_str(ncid, v, "standard_name", sn)) {
            for (auto& s : sst_standard_names) {
                if (sn.find(s) != std::string::npos) {
                    found_name = vname;
                    break;
                }
            }
        }
        if (!found_name.empty()) break;

        // Check variable name
        std::string vn(vname);
        for (auto& s : sst_names) {
            if (vn == s) {
                found_name = vn;
                break;
            }
        }
        if (!found_name.empty()) break;
    }

    nc_close(ncid);

    if (found_name.empty()) {
        throw std::runtime_error("Could not auto-detect SST variable in " + file_in);
    }
    return found_name;
}

// ---- Subset index helpers ----

static void find_subset_indices(const std::vector<double>& coord,
                                double min_val, double max_val,
                                size_t& start, size_t& count) {
    if (std::isinf(min_val) && std::isinf(max_val)) {
        start = 0;
        count = coord.size();
        return;
    }
    // Use tolerance for float-precision coordinates
    double eps = 1e-4;
    size_t first = coord.size(), last = 0;

    for (size_t i = 0; i < coord.size(); ++i) {
        if (coord[i] >= (min_val - eps) && coord[i] <= (max_val + eps)) {
            if (i < first) first = i;
            if (i > last) last = i;
        }
    }

    if (first >= coord.size()) {
        throw std::runtime_error("No coordinates found within specified range");
    }
    start = first;
    count = last - first + 1;
}

// ---- Main read function ----

// An open SST file: its grid and times (everything in `gd` but the data) and
// the part of the variable to read.
struct SstFile {
    int ncid = -1;
    int varid = -1;
    std::vector<size_t> start, count;  // hyperslab, in file dimension order
    enum class Role { LON, LAT, TIME, DEPTH, OTHER };
    std::vector<Role> role;            // of each file dimension
    GridData gd;

    SstFile() = default;
    SstFile(const SstFile&) = delete;
    SstFile& operator=(const SstFile&) = delete;
    ~SstFile() { if (ncid >= 0) nc_close(ncid); }
};

// Opens `file_in` and reads all but the data
static void open_sst(const std::string& file_in, const std::string& var_name,
                     const SubsetSpec& subset, SstFile& f) {
    GridData& gd = f.gd;
    nc_check(nc_open(file_in.c_str(), NC_NOWRITE, &f.ncid), "open " + file_in);
    const int ncid = f.ncid;

    // Get variable id
    nc_check(nc_inq_varid(ncid, var_name.c_str(), &f.varid), "inq varid " + var_name);
    const int varid = f.varid;

    // Get variable dimensions
    int ndims;
    int dimids[NC_MAX_VAR_DIMS];
    nc_check(nc_inq_var(ncid, varid, nullptr, nullptr, &ndims, dimids, nullptr),
             "inq var dims");

    // ---- Identify lon, lat, time dimensions ----
    // Two-pass strategy:
    //   Pass 1: match dimension/coordinate variable names against known patterns
    //   Pass 2: fallback via CF axis, standard_name, and units attributes
    int lon_dimid = -1, lat_dimid = -1, time_dimid = -1, depth_dimid = -1;
    int lon_varid = -1, lat_varid = -1, time_varid = -1, depth_varid = -1;

    // Helper: classify a role from name, axis, standard_name, units
    auto classify_coord = [&](int did, int cvid, const std::string& dn) {
        std::string ax, sn, un;
        nc_get_att_str(ncid, cvid, "axis", ax);
        nc_get_att_str(ncid, cvid, "standard_name", sn);
        nc_get_att_str(ncid, cvid, "units", un);

        // Longitude
        if (ax == "X" || sn == "longitude" ||
            un == "degrees_east" || un == "degree_east" ||
            dn == "lon" || dn == "longitude" || dn == "x" ||
            dn == "xt_ocean" || dn == "nav_lon" || dn == "geolon" ||
            dn == "ni" || dn == "xh") {
            if (lon_dimid < 0) { lon_dimid = did; lon_varid = cvid; }
        }
        // Latitude
        else if (ax == "Y" || sn == "latitude" ||
                 un == "degrees_north" || un == "degree_north" ||
                 dn == "lat" || dn == "latitude" || dn == "y" ||
                 dn == "yt_ocean" || dn == "nav_lat" || dn == "geolat" ||
                 dn == "nj" || dn == "yh") {
            if (lat_dimid < 0) { lat_dimid = did; lat_varid = cvid; }
        }
        // Time
        else if (ax == "T" || sn == "time" ||
                 un.find("since") != std::string::npos ||
                 dn == "time" || dn == "t" || dn == "time_counter") {
            if (time_dimid < 0) { time_dimid = did; time_varid = cvid; }
        }
        // Depth
        else if (ax == "Z" || sn == "depth" || sn == "altitude" ||
                 dn == "depth" || dn == "level" || dn == "lev" ||
                 dn == "z" || dn == "zlev") {
            if (depth_dimid < 0) { depth_dimid = did; depth_varid = cvid; }
        }
    };

    // Pass 1: look for coordinate variables whose name matches the dimension name
    for (int d = 0; d < ndims; ++d) {
        char dname[NC_MAX_NAME + 1];
        size_t dlen;
        nc_check(nc_inq_dim(ncid, dimids[d], dname, &dlen), "inq dim");
        std::string dn(dname);

        int coord_varid;
        if (nc_inq_varid(ncid, dname, &coord_varid) == NC_NOERR) {
            classify_coord(dimids[d], coord_varid, dn);
        }
    }

    // Pass 2: for any unidentified dimensions, scan ALL 1-D variables
    // that use that dimension for CF attributes
    if (lon_varid < 0 || lat_varid < 0 || time_varid < 0) {
        int total_vars;
        nc_inq_nvars(ncid, &total_vars);

        for (int d = 0; d < ndims; ++d) {
            int did = dimids[d];
            // Skip already-identified dims
            if (did == lon_dimid || did == lat_dimid ||
                did == time_dimid || did == depth_dimid) continue;

            char dname[NC_MAX_NAME + 1];
            size_t dlen;
            nc_inq_dim(ncid, did, dname, &dlen);
            std::string dn(dname);

            for (int v = 0; v < total_vars; ++v) {
                int vndims;
                int vdimids[NC_MAX_VAR_DIMS];
                nc_inq_var(ncid, v, nullptr, nullptr, &vndims, vdimids, nullptr);
                if (vndims == 1 && vdimids[0] == did) {
                    classify_coord(did, v, dn);
                    if (did == lon_dimid || did == lat_dimid ||
                        did == time_dimid || did == depth_dimid) break;
                }
            }
        }
    }

    if (lon_varid < 0 || lat_varid < 0 || time_varid < 0) {
        throw std::runtime_error("Cannot identify lon/lat/time dimensions in " + file_in +
                                 ". Ensure the file has coordinate variables with CF-compliant "
                                 "axis, standard_name, or units attributes.");
    }

    // Read full coordinate arrays
    size_t lon_len, lat_len, time_len;
    nc_check(nc_inq_dimlen(ncid, lon_dimid, &lon_len), "inq lon len");
    nc_check(nc_inq_dimlen(ncid, lat_dimid, &lat_len), "inq lat len");
    nc_check(nc_inq_dimlen(ncid, time_dimid, &time_len), "inq time len");

    std::vector<double> full_lon(lon_len), full_lat(lat_len), full_time(time_len);
    nc_check(nc_get_var_double(ncid, lon_varid, full_lon.data()), "get lon");
    nc_check(nc_get_var_double(ncid, lat_varid, full_lat.data()), "get lat");
    nc_check(nc_get_var_double(ncid, time_varid, full_time.data()), "get time");

    // Depth coordinate (only present for 4D data). Read eagerly whenever the
    // dimension exists so both the legacy single-index squeeze and the new
    // depth_min/depth_max range mode below can use it.
    std::vector<double> full_depth;
    if (depth_dimid >= 0 && depth_varid >= 0) {
        size_t depth_len;
        nc_check(nc_inq_dimlen(ncid, depth_dimid, &depth_len), "inq depth len");
        full_depth.resize(depth_len);
        nc_check(nc_get_var_double(ncid, depth_varid, full_depth.data()), "get depth");
    }
    bool depth_range_requested = !std::isinf(subset.depth_min) || !std::isinf(subset.depth_max);
    if (depth_range_requested && depth_dimid >= 0 && full_depth.empty()) {
        throw std::runtime_error("depth_range was requested but " + file_in +
                                 " has a depth dimension with no readable coordinate "
                                 "variable to select a range from.");
    }

    // Get time units
    if (!nc_get_att_str(ncid, time_varid, "units", gd.time_units)) {
        throw std::runtime_error("Cannot read time units attribute from " + file_in);
    }

    if (!nc_get_att_str(ncid, time_varid, "calendar", gd.time_calendar)) {
        gd.time_calendar = "proleptic_gregorian";
    }
    if (!nc_get_att_str(ncid, varid, "units", gd.temp_units)) {
        gd.temp_units = "unknown";
    }

    // Apply spatial subsetting
    size_t lon_start, lon_count, lat_start, lat_count;
    find_subset_indices(full_lon, subset.lon_min, subset.lon_max, lon_start, lon_count);
    find_subset_indices(full_lat, subset.lat_min, subset.lat_max, lat_start, lat_count);

    // Apply time subsetting via Julian days
    std::vector<int> full_jd;
    parse_cf_time(gd.time_units, gd.time_calendar, full_time, full_jd);

    size_t time_start = 0, time_count = time_len;
    if (!std::isinf(subset.time_min) || !std::isinf(subset.time_max)) {
        int tmin_jd = std::isinf(subset.time_min) ? full_jd.front() :
                      static_cast<int>(subset.time_min);
        int tmax_jd = std::isinf(subset.time_max) ? full_jd.back() :
                      static_cast<int>(subset.time_max);
        size_t first = time_len, last = 0;
        for (size_t i = 0; i < time_len; ++i) {
            if (full_jd[i] >= tmin_jd && full_jd[i] <= tmax_jd) {
                if (i < first) first = i;
                if (i > last) last = i;
            }
        }
        if (first >= time_len) {
                throw std::runtime_error("No time steps found within specified range");
        }
        time_start = first;
        time_count = last - first + 1;
    }

    gd.nlon = static_cast<int>(lon_count);
    gd.nlat = static_cast<int>(lat_count);
    gd.ntime = static_cast<int>(time_count);

    gd.lon.assign(full_lon.begin() + lon_start,
                  full_lon.begin() + lon_start + lon_count);
    gd.lat.assign(full_lat.begin() + lat_start,
                  full_lat.begin() + lat_start + lat_count);
    gd.time_raw.assign(full_time.begin() + time_start,
                       full_time.begin() + time_start + time_count);
    gd.time_days.assign(full_jd.begin() + time_start,
                        full_jd.begin() + time_start + time_count);

    // Resolve the depth hyperslab window (only meaningful if depth_dimid >= 0):
    //   - depth_range_requested: contiguous index range covering
    //     [depth_min, depth_max] in the file's own depth coordinate values.
    //   - else legacy squeeze: subset.depth_index (or 0 by default), count 1.
    size_t depth_start = 0, depth_count = 1;
    if (depth_dimid >= 0) {
        if (depth_range_requested) {
            find_subset_indices(full_depth, subset.depth_min, subset.depth_max,
                                depth_start, depth_count);
        } else {
            depth_start = (subset.depth_index >= 0) ?
                          static_cast<size_t>(subset.depth_index) : 0;
            depth_count = 1;
        }
    }

    // Set the depth axis
    gd.ndepth = (depth_dimid >= 0) ? static_cast<int>(depth_count) : 1;
    if (depth_dimid >= 0 && !full_depth.empty()) {
        gd.depth.assign(full_depth.begin() + depth_start,
                        full_depth.begin() + depth_start + depth_count);
    } else {
        gd.depth.clear();
    }

    // Hyperslab, in the variable's dimension order
    f.start.assign(ndims, 0);
    f.count.assign(ndims, 1);
    f.role.assign(ndims, SstFile::Role::OTHER);
    for (int d = 0; d < ndims; ++d) {
        auto set = [&](SstFile::Role role, size_t start, size_t count) {
            f.role[d] = role; f.start[d] = start; f.count[d] = count;
        };
        if (dimids[d] == lon_dimid)   set(SstFile::Role::LON, lon_start, lon_count);
        if (dimids[d] == lat_dimid)   set(SstFile::Role::LAT, lat_start, lat_count);
        if (dimids[d] == time_dimid)  set(SstFile::Role::TIME, time_start, time_count);
        if (dimids[d] == depth_dimid) set(SstFile::Role::DEPTH, depth_start, depth_count);
    }
}

// Reads the data of an open SST file into their place in a pixel-major array
// whose pixels are `stride` time steps long: the value of pixel p at the
// file's time step t goes to out[p * stride + t]. The data are read in blocks
// along one dimension, so no second copy of the whole array is held.
static void read_sst_data(const SstFile& f, double* out, size_t stride) {
    const int ndims = static_cast<int>(f.start.size());
    size_t total = 1;
    for (size_t c : f.count) total *= c;
    if (total == 0) return;

    std::vector<size_t> to(ndims, 0);  // distance in `out` along each dimension
    for (int d = 0; d < ndims; ++d) {
        const size_t level = stride, column = level * f.gd.ndepth;
        switch (f.role[d]) {
        case SstFile::Role::LON:   to[d] = column * f.gd.nlat; break;
        case SstFile::Role::LAT:   to[d] = column; break;
        case SstFile::Role::DEPTH: to[d] = level; break;
        case SstFile::Role::TIME:  to[d] = 1; break;
        case SstFile::Role::OTHER: break;
        }
    }

    // The dimension to read in blocks along: the one crossing the most of the
    // file's chunks (the slowest one when not chunked). Blocks are whole
    // chunks, so each chunk is decompressed once.
    std::vector<size_t> chunk(ndims, 1);
    int storage = NC_CONTIGUOUS;
    bool chunked = nc_inq_var_chunking(f.ncid, f.varid, &storage, chunk.data()) == NC_NOERR &&
                   storage == NC_CHUNKED;
    if (!chunked) std::fill(chunk.begin(), chunk.end(), size_t(1));
    int bd = 0;
    if (chunked) {
        size_t most = 0;
        for (int d = 0; d < ndims; ++d) {
            size_t n = (f.start[d] + f.count[d] - 1) / chunk[d] - f.start[d] / chunk[d] + 1;
            if (n > most) { most = n; bd = d; }
        }
    } else {
        while (bd < ndims - 1 && f.count[bd] == 1) ++bd;
    }
    const size_t target = size_t(1) << 24;  // values per block (128 MB)
    const size_t chunk_values = total / f.count[bd] * chunk[bd];
    const size_t step = chunk[bd] * std::max<size_t>(1, target / chunk_values);

    // Copy order: the two dimensions fastest in the file and in `out` (time)
    // are walked in small tiles, to stay in cache, the others outside them.
    const int fast = ndims - 1;
    int td = 0;
    while (f.role[td] != SstFile::Role::TIME) ++td;

    std::vector<double> buf;
    std::vector<size_t> start = f.start, count = f.count, from(ndims);
    const size_t begin = f.start[bd], end = begin + f.count[bd];
    for (size_t pos = begin; pos < end; pos = start[bd] + count[bd]) {
        start[bd] = pos;
        count[bd] = std::min(end, pos / chunk[bd] * chunk[bd] + step) - pos;
        size_t n = 1;
        for (int d = ndims - 1; d >= 0; --d) { from[d] = n; n *= count[d]; }
        buf.resize(n);
        get_real(f.ncid, f.varid, start.data(), count.data(), buf.data(), n,
                 Unpack::CF, "get sst data");

        std::vector<size_t> idx(ndims, 0);
        const double* src = buf.data();
        double* dst = out + (pos - begin) * to[bd];
        const size_t nf = (td == fast) ? 1 : count[fast], nt = count[td], tile = 16;
        for (int d = 0; d >= 0;) {
            for (size_t i0 = 0; i0 < nf; i0 += tile)
                for (size_t t0 = 0; t0 < nt; t0 += tile)
                    for (size_t i = i0; i < std::min(nf, i0 + tile); ++i)
                        for (size_t t = t0; t < std::min(nt, t0 + tile); ++t)
                            dst[i * to[fast] + t] = src[i + t * from[td]];
            // Next position along the other dimensions
            for (d = ndims - 1; d >= 0; --d) {
                if (d == fast || d == td) continue;
                src += from[d]; dst += to[d];
                if (++idx[d] < count[d]) break;
                idx[d] = 0;
                src -= from[d] * count[d]; dst -= to[d] * count[d];
            }
        }
    }
}

GridData read_sst_netcdf(const std::string& file_in,
                         const std::string& var_name,
                         const SubsetSpec& subset) {
    SstFile f;
    open_sst(file_in, var_name, subset, f);
    GridData& gd = f.gd;
    gd.sst.resize(static_cast<size_t>(gd.nlon) * gd.nlat * gd.ndepth * gd.ntime);
    read_sst_data(f, gd.sst.data(), gd.ntime);
    return std::move(gd);
}

// ---- Write climatology NetCDF ----

// zlib compression (with the shuffle filter) at the requested level; none at 0
static void def_deflate(int ncid, int varid, const WriteOpts& wo) {
    if (wo.compression > 0) nc_def_var_deflate(ncid, varid, 1, 1, wo.compression);
}

// ---- Packed storage of real-valued products ----

// The climatology and the event metrics are stored as int32 with
// scale_factor 10^-d, d the fewest decimals (0 to 9) that hold every value
// of the variable exactly: decoded by division (get_real, Unpack::DECIMAL)
// they equal the doubles computed. Rounded outputs (roundClm, roundRes) fit;
// a variable that no d fits (not rounded, or beyond the int32 range) is
// stored as double instead.
struct Packed {
    bool ok = false;      // false: store as double
    int decimals = 0;
    std::vector<int> k;   // packed values, NC_FILL_INT for NA
};

static Packed pack_exact(const double* x, size_t n) {
    Packed p;
    double pow10 = 1.0;
    for (int d = 0; d <= 9; ++d, pow10 *= 10.0) {
        bool fits = true;
        for (size_t i = 0; i < n && fits; ++i) {
            if (std::isnan(x[i])) continue;
            double k = std::round(x[i] * pow10);
            // NC_FILL_INT (-2147483647) is reserved for NA
            fits = std::fabs(k) <= 2147483646.0 && k / pow10 == x[i];
        }
        if (!fits) continue;
        p.ok = true;
        p.decimals = d;
        p.k.resize(n);
        for (size_t i = 0; i < n; ++i)
            p.k[i] = std::isnan(x[i]) ? NC_FILL_INT
                                      : static_cast<int>(std::round(x[i] * pow10));
        return p;
    }
    return p;
}

// Defines real-valued variable `name`: int32 with scale_factor and
// _FillValue when `p` packs it, else double. Always writes scale_factor for
// packed variables (also 1 for d = 0), which marks them as real-valued.
static int def_real_var(int ncid, const char* name, int ndims, const int* dims,
                        const Packed& p) {
    int vid;
    nc_check(nc_def_var(ncid, name, p.ok ? NC_INT : NC_DOUBLE, ndims, dims, &vid),
             std::string("def var ") + name);
    if (p.ok) {
        double scale = std::pow(10.0, -p.decimals);
        nc_put_att_double(ncid, vid, "scale_factor", NC_DOUBLE, 1, &scale);
        int fill = NC_FILL_INT;
        nc_put_att_int(ncid, vid, "_FillValue", NC_INT, 1, &fill);
    }
    return vid;
}

// The chunk source of a real-valued variable: its packed values or doubles
static ChunkSrc real_src(const char* name, const Packed& p, const double* x) {
    if (p.ok) return {name, p.k.data(), ChunkSrc::INT};
    return {name, x, ChunkSrc::DOUBLE};
}

// A gridded data variable to store: its netCDF id and its source array
struct GridPut {
    int varid;
    ChunkSrc src;
};

// Writes a whole variable with netCDF
static void put_var(int ncid, int varid, const ChunkSrc& c) {
    std::string what = "put " + c.name;
    switch (c.kind) {
    case ChunkSrc::DOUBLE:
        nc_check(nc_put_var_double(ncid, varid, static_cast<const double*>(c.data)), what);
        break;
    case ChunkSrc::FLOAT:
        nc_check(nc_put_var_float(ncid, varid, static_cast<const float*>(c.data)), what);
        break;
    case ChunkSrc::SCHAR:
        nc_check(nc_put_var_schar(ncid, varid, static_cast<const signed char*>(c.data)), what);
        break;
    case ChunkSrc::INT:
        nc_check(nc_put_var_int(ncid, varid, static_cast<const int*>(c.data)), what);
        break;
    }
}

// Stores the gridded variables of a file whose definitions and coordinates
// are complete, then closes it. Compressed variables are compressed on all
// threads and stored through HDF5 (hw3_h5chunk.h) when the build allows it;
// the rest are written with netCDF.
static void put_gridded_and_close(int ncid, const std::string& file,
                                  const std::vector<GridPut>& vars,
                                  const WriteOpts& wo) {
    std::vector<bool> done(vars.size(), false);
    if (wo.compression > 0 && h5_direct_available()) {
        nc_check(nc_close(ncid), "close " + file);
        std::vector<ChunkSrc> srcs;
        for (const auto& v : vars) srcs.push_back(v.src);
        done = h5_write_chunks(file, srcs, wo.n_threads);
        if (std::all_of(done.begin(), done.end(), [](bool d) { return d; })) return;
        nc_check(nc_open(file.c_str(), NC_WRITE, &ncid), "reopen " + file);
    }
    for (size_t i = 0; i < vars.size(); ++i) {
        if (!done[i]) put_var(ncid, vars[i].varid, vars[i].src);
    }
    nc_check(nc_close(ncid), "close " + file);
}

std::string pctile_suffix(double pctile) {
    char buf[40];
    snprintf(buf, sizeof(buf), "_p%.10g", pctile);
    return buf;
}

int pack_floats(float* x, size_t n, int n_threads) {
    // In blocks, on all threads; memcpy because x holds floats, then ints
    const size_t block = 1 << 20;
    const int nblocks = static_cast<int>((n + block - 1) / block);
    const int nt = n_threads > 0 ? n_threads : get_threads();
    double pow10 = 1.0;
    for (int d = 0; d <= 9; ++d, pow10 *= 10.0) {
        std::atomic<bool> fits(true);
        parallel_for(nblocks, nt, [&](int, int b) {
            if (!fits) return;
            const size_t end = std::min(n, (b + size_t(1)) * block);
            for (size_t i = b * block; i < end; ++i) {
                if (std::isnan(x[i])) continue;
                double k = std::round(x[i] * pow10);
                // NC_FILL_INT (-2147483647) is reserved for NaN
                if (!(std::fabs(k) <= 2147483646.0) || static_cast<float>(k / pow10) != x[i]) {
                    fits = false;
                    return;
                }
            }
        }, [](int) {});
        if (!fits) continue;
        parallel_for(nblocks, nt, [&](int, int b) {
            const size_t end = std::min(n, (b + size_t(1)) * block);
            for (size_t i = b * block; i < end; ++i) {
                int k = std::isnan(x[i]) ? NC_FILL_INT
                                         : static_cast<int>(std::round(x[i] * pow10));
                std::memcpy(x + i, &k, sizeof(k));
            }
        }, [](int) {});
        return d;
    }
    return -1;
}

void write_clim_netcdf(const std::string& file_out,
                       const std::vector<double>& lon,
                       const std::vector<double>& lat,
                       int nlon, int nlat,
                       const std::vector<double>& seas,
                       const std::vector<const std::vector<double>*>& thresh,
                       const std::vector<double>& var,
                       bool has_var,
                       const std::string& source_file,
                       const std::string& clim_period_start,
                       const std::string& clim_period_end,
                       const std::vector<double>& pctile,
                       int windowHalfWidth,
                       int smoothPercentileWidth,
                       const std::string& temp_units,
                       int ndepth,
                       const std::vector<double>& depth,
                       const WriteOpts& wo) {
    int ncid;
    nc_check(nc_create(file_out.c_str(), NC_NETCDF4 | NC_CLOBBER, &ncid),
             "create " + file_out);

    bool has_depth = (ndepth > 1) && !depth.empty();
    // Legacy single-level squeeze (SubsetSpec::depth_index) from a
    // depth-bearing source: no depth dimension is written (unchanged 3D
    // schema), but the resolved depth value is recorded as a global
    // attribute so detect_event3() can match its SST read to the same
    // level instead of silently defaulting to depth index 0.
    bool has_depth_attr = !has_depth && (ndepth == 1) && !depth.empty();

    // Define dimensions
    int lon_dimid, lat_dimid, doy_dimid, depth_dimid = -1;
    nc_check(nc_def_dim(ncid, "lon", nlon, &lon_dimid), "def dim lon");
    nc_check(nc_def_dim(ncid, "lat", nlat, &lat_dimid), "def dim lat");
    nc_check(nc_def_dim(ncid, "doy", 366, &doy_dimid), "def dim doy");
    if (has_depth) {
        nc_check(nc_def_dim(ncid, "depth", ndepth, &depth_dimid), "def dim depth");
    }

    // Define coordinate variables
    int lon_varid, lat_varid, doy_varid, depth_varid = -1;
    nc_check(nc_def_var(ncid, "lon", NC_DOUBLE, 1, &lon_dimid, &lon_varid), "def var lon");
    nc_check(nc_def_var(ncid, "lat", NC_DOUBLE, 1, &lat_dimid, &lat_varid), "def var lat");
    nc_check(nc_def_var(ncid, "doy", NC_INT, 1, &doy_dimid, &doy_varid), "def var doy");
    if (has_depth) {
        nc_check(nc_def_var(ncid, "depth", NC_DOUBLE, 1, &depth_dimid, &depth_varid), "def var depth");
        nc_put_att_text(ncid, depth_varid, "units", 1, "m");
        nc_put_att_text(ncid, depth_varid, "positive", 4, "down");
        nc_put_att_text(ncid, depth_varid, "axis", 1, "Z");
        nc_put_att_text(ncid, depth_varid, "standard_name", 5, "depth");
    }

    nc_put_att_text(ncid, lon_varid, "units", 12, "degrees_east");
    nc_put_att_text(ncid, lon_varid, "axis", 1, "X");
    nc_put_att_text(ncid, lat_varid, "units", 13, "degrees_north");
    nc_put_att_text(ncid, lat_varid, "axis", 1, "Y");
    nc_put_att_text(ncid, doy_varid, "long_name", 11, "day_of_year");

    // Define data variables: [lon, lat, doy] (3D) or [lon, lat, depth, doy] (4D)
    int dims3[3] = {lon_dimid, lat_dimid, doy_dimid};
    int dims4[4] = {lon_dimid, lat_dimid, depth_dimid, doy_dimid};
    int ndims_data = has_depth ? 4 : 3;
    int* dims_data = has_depth ? dims4 : dims3;
    int var_varid;
    Packed p_seas = pack_exact(seas.data(), seas.size());
    Packed p_var = has_var ? pack_exact(var.data(), var.size()) : Packed();
    int seas_varid = def_real_var(ncid, "seas", ndims_data, dims_data, p_seas);

    nc_put_att_str(ncid, seas_varid, "long_name", "seasonal climatology");
    nc_put_att_text(ncid, seas_varid, "units", temp_units.size(), temp_units.c_str());

    // One threshold is "thresh"; several are "thresh_p90", "thresh_p10", ...,
    // each recording its percentile
    std::vector<std::string> thresh_names;
    std::vector<Packed> p_thresh;
    std::vector<int> thresh_varids;
    for (size_t k = 0; k < thresh.size(); ++k) {
        std::string name = "thresh";
        if (thresh.size() > 1) name += pctile_suffix(pctile[k]);
        thresh_names.push_back(name);
        p_thresh.push_back(pack_exact(thresh[k]->data(), thresh[k]->size()));
        int vid = def_real_var(ncid, name.c_str(), ndims_data, dims_data, p_thresh[k]);
        thresh_varids.push_back(vid);
        nc_put_att_str(ncid, vid, "long_name", "threshold climatology");
        nc_put_att_text(ncid, vid, "units", temp_units.size(), temp_units.c_str());
        if (thresh.size() > 1)
            nc_put_att_double(ncid, vid, "pctile", NC_DOUBLE, 1, &pctile[k]);
    }

    // Enable compression
    def_deflate(ncid, seas_varid, wo);
    for (int vid : thresh_varids) def_deflate(ncid, vid, wo);

    if (has_var) {
        var_varid = def_real_var(ncid, "var", ndims_data, dims_data, p_var);
        nc_put_att_str(ncid, var_varid, "long_name", "variance climatology");
        def_deflate(ncid, var_varid, wo);
    }

    // Global attributes
    nc_put_att_text(ncid, NC_GLOBAL, "source_file",
                    source_file.size(), source_file.c_str());
    nc_put_att_text(ncid, NC_GLOBAL, "climatologyPeriod_start",
                    clim_period_start.size(), clim_period_start.c_str());
    nc_put_att_text(ncid, NC_GLOBAL, "climatologyPeriod_end",
                    clim_period_end.size(), clim_period_end.c_str());
    if (!pctile.empty())
        nc_put_att_double(ncid, NC_GLOBAL, "pctile", NC_DOUBLE, pctile.size(), pctile.data());
    nc_put_att_int(ncid, NC_GLOBAL, "windowHalfWidth", NC_INT, 1, &windowHalfWidth);
    nc_put_att_int(ncid, NC_GLOBAL, "smoothPercentileWidth", NC_INT, 1, &smoothPercentileWidth);
    if (has_depth_attr) {
        nc_put_att_double(ncid, NC_GLOBAL, "depth_value", NC_DOUBLE, 1, &depth[0]);
    }
    const char* conv = "CF-1.8";
    nc_put_att_text(ncid, NC_GLOBAL, "Conventions", 6, conv);
    const char* created_by = "heatwave3";
    nc_put_att_text(ncid, NC_GLOBAL, "created_by", 9, created_by);
    nc_put_att_text(ncid, NC_GLOBAL, "hw3_product", 11, "climatology");

    nc_check(nc_enddef(ncid), "enddef");

    // Write coordinates
    nc_check(nc_put_var_double(ncid, lon_varid, lon.data()), "put lon");
    nc_check(nc_put_var_double(ncid, lat_varid, lat.data()), "put lat");
    if (has_depth) {
        nc_check(nc_put_var_double(ncid, depth_varid, depth.data()), "put depth");
    }
    std::vector<int> doy_vals(366);
    for (int i = 0; i < 366; ++i) doy_vals[i] = i + 1;
    nc_check(nc_put_var_int(ncid, doy_varid, doy_vals.data()), "put doy");

    // Write data — input layout is [pixel][doy] where
    // pixel = (ilon*nlat + ilat)*ndepth + idepth, matching NetCDF layout
    // [lon][lat][doy] (3D) or [lon][lat][depth][doy] (4D). Same order in
    // both cases, so write directly with no reordering.
    std::vector<GridPut> grid = {
        {seas_varid, real_src("seas", p_seas, seas.data())}};
    for (size_t k = 0; k < thresh.size(); ++k)
        grid.push_back({thresh_varids[k],
                        real_src(thresh_names[k].c_str(), p_thresh[k], thresh[k]->data())});
    if (has_var) grid.push_back({var_varid, real_src("var", p_var, var.data())});
    put_gridded_and_close(ncid, file_out, grid, wo);
}

// ---- Read climatology NetCDF ----

// Data variables are read as one block, so they must be stored in the layout
// write_clim_netcdf() writes: [lon, lat, doy] or [lon, lat, depth, doy]. A
// transposed copy (e.g. reordered by another tool) would otherwise be read
// without error and give wrong values.
static void check_clim_dims(int ncid, int varid, const std::string& var,
                            const std::vector<int>& want, const std::string& file) {
    int ndims;
    int dimids[NC_MAX_VAR_DIMS];
    nc_check(nc_inq_var(ncid, varid, nullptr, nullptr, &ndims, dimids, nullptr),
             "inq var dims " + var);
    bool ok = ndims == static_cast<int>(want.size());
    for (int d = 0; ok && d < ndims; ++d) ok = dimids[d] == want[d];
    if (ok) return;
    std::string got;
    for (int d = 0; d < ndims; ++d) {
        char dn[NC_MAX_NAME + 1];
        nc_inq_dimname(ncid, dimids[d], dn);
        got += (d ? ", " : "") + std::string(dn);
    }
    nc_close(ncid);
    throw std::runtime_error(
        file + ": '" + var + "' is stored as (" + got + "); a heatwave3 climatology "
        "stores it as (lon, lat, doy), or (lon, lat, depth, doy) with depth.");
}

// A scalar numeric attribute; NaN when absent, not numeric or not scalar
static double att_scalar(int ncid, int varid, const char* name) {
    nc_type type;
    size_t len;
    double v;
    if (nc_inq_att(ncid, varid, name, &type, &len) != NC_NOERR || len != 1 ||
        nc_get_att_double(ncid, varid, name, &v) != NC_NOERR) return NA_DOUBLE;
    return v;
}

static std::vector<ClimThreshold> clim_thresholds(int ncid) {
    std::vector<ClimThreshold> out;
    int nvars;
    nc_check(nc_inq_nvars(ncid, &nvars), "inq nvars");
    for (int v = 0; v < nvars; ++v) {
        char vn[NC_MAX_NAME + 1];
        nc_check(nc_inq_varname(ncid, v, vn), "inq varname");
        std::string name = vn;
        if (name == "thresh") {
            out.push_back({name, att_scalar(ncid, NC_GLOBAL, "pctile")});
        } else if (name.rfind("thresh_p", 0) == 0) {
            double p = att_scalar(ncid, v, "pctile");
            if (!is_na(p)) out.push_back({name, p});
        }
    }
    return out;
}

std::vector<ClimThreshold> clim_thresholds(const std::string& clim_file) {
    int ncid;
    nc_check(nc_open(clim_file.c_str(), NC_NOWRITE, &ncid), "open " + clim_file);
    std::vector<ClimThreshold> out = clim_thresholds(ncid);
    nc_close(ncid);
    return out;
}

// Name of the threshold variable for `pctile` (NaN: the only one)
static std::string choose_threshold(int ncid, double pctile, const std::string& file) {
    std::vector<ClimThreshold> th = clim_thresholds(ncid);
    if (th.empty())
        throw std::runtime_error(file + " is not a heatwave3 climatology: no threshold variable.");
    if (is_na(pctile) && th.size() == 1) return th[0].name;
    std::string have;
    for (const auto& t : th) {
        if (t.pctile == pctile) return t.name;
        char num[32];
        snprintf(num, sizeof(num), "%.10g", t.pctile);
        have += (have.empty() ? "" : ", ") + (is_na(t.pctile) ? "not recorded" : std::string(num));
    }
    if (is_na(pctile))
        throw std::runtime_error(file + " holds several thresholds (pctile = " + have +
                                 "): choose one with 'pctile'.");
    char num[32];
    snprintf(num, sizeof(num), "%.10g", pctile);
    throw std::runtime_error(file + " has no threshold for pctile = " + num +
                             " (available: " + have + ").");
}

ClimData read_clim_netcdf(const std::string& clim_file, const SubsetSpec& region,
                          double pctile) {
    ClimData cd;
    int ncid;
    nc_check(nc_open(clim_file.c_str(), NC_NOWRITE, &ncid), "open " + clim_file);

    int lon_varid, lat_varid, seas_varid, thresh_varid;
    nc_check(nc_inq_varid(ncid, "lon", &lon_varid), "inq lon");
    nc_check(nc_inq_varid(ncid, "lat", &lat_varid), "inq lat");
    nc_check(nc_inq_varid(ncid, "seas", &seas_varid), "inq seas");
    std::string thresh_name;
    try {
        thresh_name = choose_threshold(ncid, pctile, clim_file);
    } catch (...) {
        nc_close(ncid);
        throw;
    }
    nc_check(nc_inq_varid(ncid, thresh_name.c_str(), &thresh_varid), "inq " + thresh_name);
    for (const auto& t : clim_thresholds(ncid))
        if (t.name == thresh_name) cd.pctile = t.pctile;

    int lon_dimid, lat_dimid, doy_dimid;
    nc_check(nc_inq_dimid(ncid, "lon", &lon_dimid), "inq dim lon");
    nc_check(nc_inq_dimid(ncid, "lat", &lat_dimid), "inq dim lat");
    nc_check(nc_inq_dimid(ncid, "doy", &doy_dimid), "inq dim doy");

    size_t nlon, nlat, ndoy;
    nc_check(nc_inq_dimlen(ncid, lon_dimid, &nlon), "inq nlon");
    nc_check(nc_inq_dimlen(ncid, lat_dimid, &nlat), "inq nlat");
    nc_check(nc_inq_dimlen(ncid, doy_dimid, &ndoy), "inq ndoy");

    // Optional lon/lat window (region); the whole grid by default
    std::vector<double> full_lon(nlon), full_lat(nlat);
    nc_check(nc_get_var_double(ncid, lon_varid, full_lon.data()), "get lon");
    nc_check(nc_get_var_double(ncid, lat_varid, full_lat.data()), "get lat");
    size_t lon_start, lon_count, lat_start, lat_count;
    try {
        find_subset_indices(full_lon, region.lon_min, region.lon_max, lon_start, lon_count);
        find_subset_indices(full_lat, region.lat_min, region.lat_max, lat_start, lat_count);
    } catch (...) {
        nc_close(ncid);
        throw;
    }
    cd.lon.assign(full_lon.begin() + lon_start, full_lon.begin() + lon_start + lon_count);
    cd.lat.assign(full_lat.begin() + lat_start, full_lat.begin() + lat_start + lat_count);

    cd.nlon = static_cast<int>(lon_count);
    cd.nlat = static_cast<int>(lat_count);
    cd.ndoy = static_cast<int>(ndoy);

    // Optional depth dimension (depth-resolved climatology written with
    // ndepth > 1). Absent in ordinary 3D climatology files.
    int depth_dimid = -1;
    if (nc_inq_dimid(ncid, "depth", &depth_dimid) == NC_NOERR) {
        size_t ndepth;
        nc_check(nc_inq_dimlen(ncid, depth_dimid, &ndepth), "inq ndepth");
        cd.ndepth = static_cast<int>(ndepth);
        int depth_varid;
        nc_check(nc_inq_varid(ncid, "depth", &depth_varid), "inq depth");
        cd.depth.resize(ndepth);
        nc_check(nc_get_var_double(ncid, depth_varid, cd.depth.data()), "get depth");
    } else {
        depth_dimid = -1;
        // Legacy single-level squeeze: no depth dimension, but the resolved
        // depth value may be recorded as a global attribute (see
        // write_clim_netcdf). cd.ndepth stays 1; cd.depth carries the one
        // value so detect_event3() can match its SST read to the same level.
        double depth_val;
        if (nc_get_att_double(ncid, NC_GLOBAL, "depth_value", &depth_val) == NC_NOERR) {
            cd.depth = {depth_val};
        }
    }

    std::vector<int> want = {lon_dimid, lat_dimid};
    std::vector<size_t> start = {lon_start, lat_start}, count = {lon_count, lat_count};
    if (depth_dimid >= 0) {
        want.push_back(depth_dimid);
        start.push_back(0);
        count.push_back(static_cast<size_t>(cd.ndepth));
    }
    want.push_back(doy_dimid);
    start.push_back(0);
    count.push_back(ndoy);
    check_clim_dims(ncid, seas_varid, "seas", want, clim_file);
    check_clim_dims(ncid, thresh_varid, thresh_name, want, clim_file);

    size_t total = lon_count * lat_count * static_cast<size_t>(cd.ndepth) * ndoy;
    cd.seas.resize(total);
    cd.thresh.resize(total);
    get_real(ncid, seas_varid, start.data(), count.data(), cd.seas.data(), total,
             Unpack::DECIMAL, "get seas");
    get_real(ncid, thresh_varid, start.data(), count.data(), cd.thresh.data(), total,
             Unpack::DECIMAL, "get " + thresh_name);

    // Check for var
    int var_varid;
    if (nc_inq_varid(ncid, "var", &var_varid) == NC_NOERR) {
        check_clim_dims(ncid, var_varid, "var", want, clim_file);
        cd.var.resize(total);
        get_real(ncid, var_varid, start.data(), count.data(), cd.var.data(), total,
                 Unpack::DECIMAL, "get var");
    }

    nc_close(ncid);
    return cd;
}

// ---- Read event NetCDF (ragged array) ----

EventData read_event_netcdf(const std::string& event_file) {
    EventData ed;
    int ncid;
    nc_check(nc_open(event_file.c_str(), NC_NOWRITE, &ncid), "open " + event_file);

    int event_dimid;
    nc_check(nc_inq_dimid(ncid, "event", &event_dimid), "inq dim event");
    size_t nevents;
    nc_check(nc_inq_dimlen(ncid, event_dimid, &nevents), "inq nevents");
    ed.nevents = static_cast<int>(nevents);

    auto read_dvec = [&](const char* name, std::vector<double>& v) {
        int vid;
        nc_check(nc_inq_varid(ncid, name, &vid), std::string("inq ") + name);
        v.resize(nevents);
        get_real(ncid, vid, nullptr, nullptr, v.data(), nevents, Unpack::DECIMAL,
                 std::string("get ") + name);
    };
    auto read_ivec = [&](const char* name, std::vector<int>& v) {
        int vid;
        nc_check(nc_inq_varid(ncid, name, &vid), std::string("inq ") + name);
        v.resize(nevents);
        nc_check(nc_get_var_int(ncid, vid, v.data()), std::string("get ") + name);
    };

    read_dvec("lon", ed.lon);
    read_dvec("lat", ed.lat);
    read_ivec("pixel_index", ed.pixel_index);
    read_ivec("event_no", ed.event_no);
    read_ivec("date_start", ed.date_start);
    read_ivec("date_peak", ed.date_peak);
    read_ivec("date_end", ed.date_end);
    read_ivec("duration", ed.duration);
    read_dvec("intensity_mean", ed.intensity_mean);
    read_dvec("intensity_max", ed.intensity_max);
    read_dvec("intensity_var", ed.intensity_var);
    read_dvec("intensity_cumulative", ed.intensity_cumulative);
    read_dvec("intensity_mean_relThresh", ed.intensity_mean_relThresh);
    read_dvec("intensity_max_relThresh", ed.intensity_max_relThresh);
    read_dvec("intensity_var_relThresh", ed.intensity_var_relThresh);
    read_dvec("intensity_cumulative_relThresh", ed.intensity_cumulative_relThresh);
    read_dvec("intensity_mean_abs", ed.intensity_mean_abs);
    read_dvec("intensity_max_abs", ed.intensity_max_abs);
    read_dvec("intensity_var_abs", ed.intensity_var_abs);
    read_dvec("intensity_cumulative_abs", ed.intensity_cumulative_abs);
    read_dvec("rate_onset", ed.rate_onset);
    read_dvec("rate_decline", ed.rate_decline);

    // Optional category fields (may not exist in older files)
    auto try_read_ivec = [&](const char* name, std::vector<int>& v) {
        int vid;
        if (nc_inq_varid(ncid, name, &vid) == NC_NOERR) {
            v.resize(nevents);
            nc_get_var_int(ncid, vid, v.data());
        }
    };
    auto try_read_dvec = [&](const char* name, std::vector<double>& v) {
        int vid;
        if (nc_inq_varid(ncid, name, &vid) == NC_NOERR) {
            v.resize(nevents);
            get_real(ncid, vid, nullptr, nullptr, v.data(), nevents, Unpack::DECIMAL,
                     std::string("get ") + name);
        }
    };

    try_read_ivec("category", ed.category);
    try_read_dvec("p_moderate", ed.p_moderate);
    try_read_dvec("p_strong", ed.p_strong);
    try_read_dvec("p_severe", ed.p_severe);
    try_read_dvec("p_extreme", ed.p_extreme);
    try_read_ivec("season", ed.season);
    try_read_dvec("depth", ed.depth);

    // Parse reference date from date_start units attribute
    int ds_vid;
    nc_check(nc_inq_varid(ncid, "date_start", &ds_vid), "inq date_start");
    std::string units_str;
    nc_get_att_str(ncid, ds_vid, "units", units_str);
    // Parse "days since YYYY-MM-DD"
    std::regex re(R"(days\s+since\s+(\d{4})-(\d{1,2})-(\d{1,2}))");
    std::smatch match;
    if (std::regex_search(units_str, match, re)) {
        int ry = std::stoi(match[1].str());
        int rm = std::stoi(match[2].str());
        int rd = std::stoi(match[3].str());
        ed.ref_date_jd = date_to_jd(ry, rm, rd);
    } else {
        ed.ref_date_jd = 0;
    }

    ed.pctile = att_scalar(ncid, NC_GLOBAL, "pctile");
    double cold = att_scalar(ncid, NC_GLOBAL, "coldSpells");
    if (!is_na(cold)) ed.coldSpells = cold != 0;

    nc_close(ncid);
    return ed;
}

// ---- Write event NetCDF (ragged array) ----

void write_event_netcdf(const std::string& file_out,
                        const std::vector<double>& event_lon,
                        const std::vector<double>& event_lat,
                        const std::vector<int>& pixel_index,
                        const std::vector<EventResult>& events,
                        const std::vector<int>& date_start,
                        const std::vector<int>& date_peak,
                        const std::vector<int>& date_end,
                        int ref_date_jd,
                        const std::string& source_file,
                        const std::string& clim_file,
                        int minDuration,
                        int maxGap,
                        bool coldSpells,
                        bool southHemisphere,
                        const std::string& temp_units,
                        const std::vector<double>& event_depth,
                        const WriteOpts& wo,
                        double pctile) {
    int ncid;
    nc_check(nc_create(file_out.c_str(), NC_NETCDF4 | NC_CLOBBER, &ncid),
             "create " + file_out);

    size_t nevents = events.size();
    bool has_depth = !event_depth.empty();

    // Extract fields into contiguous arrays
    std::vector<int> eno(nevents), dur(nevents);
    std::vector<double> im(nevents), ix(nevents), iv(nevents), ic(nevents);
    std::vector<double> imrt(nevents), ixrt(nevents), ivrt(nevents), icrt(nevents);
    std::vector<double> ima(nevents), ixa(nevents), iva(nevents), ica(nevents);
    std::vector<double> ro(nevents), rd(nevents);
    std::vector<int> cat(nevents), sea(nevents);
    std::vector<double> pm(nevents), ps(nevents), pv2(nevents), pex(nevents);

    for (size_t i = 0; i < nevents; ++i) {
        const auto& e = events[i];
        eno[i] = e.event_no;
        dur[i] = e.duration;
        im[i] = e.intensity_mean;
        ix[i] = e.intensity_max;
        iv[i] = e.intensity_var;
        ic[i] = e.intensity_cumulative;
        imrt[i] = e.intensity_mean_relThresh;
        ixrt[i] = e.intensity_max_relThresh;
        ivrt[i] = e.intensity_var_relThresh;
        icrt[i] = e.intensity_cumulative_relThresh;
        ima[i] = e.intensity_mean_abs;
        ixa[i] = e.intensity_max_abs;
        iva[i] = e.intensity_var_abs;
        ica[i] = e.intensity_cumulative_abs;
        ro[i] = e.rate_onset;
        rd[i] = e.rate_decline;
        cat[i] = e.category;
        pm[i] = e.p_moderate;
        ps[i] = e.p_strong;
        pv2[i] = e.p_severe;
        pex[i] = e.p_extreme;
        sea[i] = e.season;
    }

    // Define event dimension
    int event_dimid;
    nc_check(nc_def_dim(ncid, "event", nevents, &event_dimid), "def dim event");

    // Helper to define and register a double variable on event dim
    auto def_dvar = [&](const char* name, const char* long_name, const char* units) -> int {
        int vid;
        nc_check(nc_def_var(ncid, name, NC_DOUBLE, 1, &event_dimid, &vid), name);
        nc_put_att_text(ncid, vid, "long_name", strlen(long_name), long_name);
        if (units) nc_put_att_text(ncid, vid, "units", strlen(units), units);
        def_deflate(ncid, vid, wo);
        return vid;
    };
    // An event metric: packed int32 when exact (pack_exact), else double
    std::map<std::string, Packed> packs;
    auto def_mvar = [&](const char* name, const char* long_name, const char* units,
                        const std::vector<double>& x) -> int {
        Packed& pk = packs[name] = pack_exact(x.data(), nevents);
        int vid = def_real_var(ncid, name, 1, &event_dimid, pk);
        nc_put_att_text(ncid, vid, "long_name", strlen(long_name), long_name);
        if (units) nc_put_att_text(ncid, vid, "units", strlen(units), units);
        def_deflate(ncid, vid, wo);
        return vid;
    };
    auto def_ivar = [&](const char* name, const char* long_name, const char* units) -> int {
        int vid;
        nc_check(nc_def_var(ncid, name, NC_INT, 1, &event_dimid, &vid), name);
        nc_put_att_text(ncid, vid, "long_name", strlen(long_name), long_name);
        if (units) nc_put_att_text(ncid, vid, "units", strlen(units), units);
        def_deflate(ncid, vid, wo);
        return vid;
    };

    int v_lon = def_dvar("lon", "longitude", "degrees_east");
    int v_lat = def_dvar("lat", "latitude", "degrees_north");
    int v_pixel = def_ivar("pixel_index", "pixel index (ilon * nlat + ilat)", nullptr);
    int v_eno = def_ivar("event_no", "event number within pixel", nullptr);
    int v_ds = def_ivar("date_start", "start date", "days since reference");
    int v_dp = def_ivar("date_peak", "peak date", "days since reference");
    int v_de = def_ivar("date_end", "end date", "days since reference");
    int v_dur = def_ivar("duration", "event duration", "days");
    std::string cumulative_units = temp_units + " days";
    std::string rate_units = temp_units + "/day";
    int v_im = def_mvar("intensity_mean", "mean intensity", temp_units.c_str(), im);
    int v_ix = def_mvar("intensity_max", "maximum intensity", temp_units.c_str(), ix);
    int v_iv = def_mvar("intensity_var", "intensity variability", temp_units.c_str(), iv);
    int v_ic = def_mvar("intensity_cumulative", "cumulative intensity", cumulative_units.c_str(), ic);
    int v_imrt = def_mvar("intensity_mean_relThresh", "mean intensity rel. threshold", temp_units.c_str(), imrt);
    int v_ixrt = def_mvar("intensity_max_relThresh", "max intensity rel. threshold", temp_units.c_str(), ixrt);
    int v_ivrt = def_mvar("intensity_var_relThresh", "intensity var rel. threshold", temp_units.c_str(), ivrt);
    int v_icrt = def_mvar("intensity_cumulative_relThresh", "cumulative intensity rel. threshold", cumulative_units.c_str(), icrt);
    int v_ima = def_mvar("intensity_mean_abs", "mean absolute intensity", temp_units.c_str(), ima);
    int v_ixa = def_mvar("intensity_max_abs", "max absolute intensity", temp_units.c_str(), ixa);
    int v_iva = def_mvar("intensity_var_abs", "absolute intensity variability", temp_units.c_str(), iva);
    int v_ica = def_mvar("intensity_cumulative_abs", "cumulative absolute intensity", cumulative_units.c_str(), ica);
    int v_ro = def_mvar("rate_onset", "onset rate", rate_units.c_str(), ro);
    int v_rd = def_mvar("rate_decline", "decline rate", rate_units.c_str(), rd);
    int v_cat = def_ivar("category", "event category", nullptr);
    int v_pm = def_mvar("p_moderate", "proportion moderate", nullptr, pm);
    int v_ps = def_mvar("p_strong", "proportion strong", nullptr, ps);
    int v_pv = def_mvar("p_severe", "proportion severe", nullptr, pv2);
    int v_pe = def_mvar("p_extreme", "proportion extreme", nullptr, pex);
    int v_sea = def_ivar("season", "peak season", nullptr);
    int v_depth = has_depth ? def_dvar("depth", "depth", "m") : -1;

    // Reference date attribute
    int ref_y, ref_m, ref_d;
    jd_to_date(ref_date_jd, ref_y, ref_m, ref_d);
    char ref_str[32];
    snprintf(ref_str, sizeof(ref_str), "%04d-%02d-%02d", ref_y, ref_m, ref_d);
    std::string ref_units = std::string("days since ") + ref_str;
    nc_put_att_text(ncid, v_ds, "units", ref_units.size(), ref_units.c_str());
    nc_put_att_text(ncid, v_dp, "units", ref_units.size(), ref_units.c_str());
    nc_put_att_text(ncid, v_de, "units", ref_units.size(), ref_units.c_str());

    // Global attributes
    nc_put_att_text(ncid, NC_GLOBAL, "source_file",
                    source_file.size(), source_file.c_str());
    nc_put_att_text(ncid, NC_GLOBAL, "climatology_file",
                    clim_file.size(), clim_file.c_str());
    nc_put_att_int(ncid, NC_GLOBAL, "minDuration", NC_INT, 1, &minDuration);
    nc_put_att_int(ncid, NC_GLOBAL, "maxGap", NC_INT, 1, &maxGap);
    int cs = coldSpells ? 1 : 0;
    nc_put_att_int(ncid, NC_GLOBAL, "coldSpells", NC_INT, 1, &cs);
    if (!is_na(pctile)) nc_put_att_double(ncid, NC_GLOBAL, "pctile", NC_DOUBLE, 1, &pctile);
    const char* conv = "CF-1.8";
    nc_put_att_text(ncid, NC_GLOBAL, "Conventions", 6, conv);
    const char* created_by = "heatwave3";
    nc_put_att_text(ncid, NC_GLOBAL, "created_by", 9, created_by);
    const char* hemi = southHemisphere ? "south" : "north";
    nc_put_att_text(ncid, NC_GLOBAL, "hemisphere", strlen(hemi), hemi);
    nc_put_att_text(ncid, NC_GLOBAL, "hw3_product", 6, "events");

    nc_check(nc_enddef(ncid), "enddef");

    // Store every column; compressed columns are compressed on all threads
    // (put_gridded_and_close), which was the single-threaded part of writing
    // large event tables.
    using K = ChunkSrc;
    std::vector<GridPut> cols = {
        {v_lon, {"lon", event_lon.data(), K::DOUBLE}},
        {v_lat, {"lat", event_lat.data(), K::DOUBLE}},
        {v_pixel, {"pixel_index", pixel_index.data(), K::INT}},
        {v_eno, {"event_no", eno.data(), K::INT}},
        {v_ds, {"date_start", date_start.data(), K::INT}},
        {v_dp, {"date_peak", date_peak.data(), K::INT}},
        {v_de, {"date_end", date_end.data(), K::INT}},
        {v_dur, {"duration", dur.data(), K::INT}},
        {v_im, real_src("intensity_mean", packs["intensity_mean"], im.data())},
        {v_ix, real_src("intensity_max", packs["intensity_max"], ix.data())},
        {v_iv, real_src("intensity_var", packs["intensity_var"], iv.data())},
        {v_ic, real_src("intensity_cumulative", packs["intensity_cumulative"], ic.data())},
        {v_imrt, real_src("intensity_mean_relThresh", packs["intensity_mean_relThresh"], imrt.data())},
        {v_ixrt, real_src("intensity_max_relThresh", packs["intensity_max_relThresh"], ixrt.data())},
        {v_ivrt, real_src("intensity_var_relThresh", packs["intensity_var_relThresh"], ivrt.data())},
        {v_icrt, real_src("intensity_cumulative_relThresh", packs["intensity_cumulative_relThresh"], icrt.data())},
        {v_ima, real_src("intensity_mean_abs", packs["intensity_mean_abs"], ima.data())},
        {v_ixa, real_src("intensity_max_abs", packs["intensity_max_abs"], ixa.data())},
        {v_iva, real_src("intensity_var_abs", packs["intensity_var_abs"], iva.data())},
        {v_ica, real_src("intensity_cumulative_abs", packs["intensity_cumulative_abs"], ica.data())},
        {v_ro, real_src("rate_onset", packs["rate_onset"], ro.data())},
        {v_rd, real_src("rate_decline", packs["rate_decline"], rd.data())},
        {v_cat, {"category", cat.data(), K::INT}},
        {v_pm, real_src("p_moderate", packs["p_moderate"], pm.data())},
        {v_ps, real_src("p_strong", packs["p_strong"], ps.data())},
        {v_pv, real_src("p_severe", packs["p_severe"], pv2.data())},
        {v_pe, real_src("p_extreme", packs["p_extreme"], pex.data())},
        {v_sea, {"season", sea.data(), K::INT}},
    };
    if (has_depth) cols.push_back({v_depth, {"depth", event_depth.data(), K::DOUBLE}});
    put_gridded_and_close(ncid, file_out, cols, wo);
}

// ---- Write per-day NetCDF ([lon, lat, time]) ----

void create_daily_netcdf(const std::string& file_out,
                         const std::vector<double>& lon,
                         const std::vector<double>& lat,
                         int nlon, int nlat, int ntime,
                         const std::vector<int>& time_days,
                         const DailyArrays& a,
                         const std::vector<double>& pctile,
                         const std::vector<bool>& coldSpells,
                         const std::string& product,
                         const std::string& source_file,
                         const std::string& clim_file,
                         int minDuration,
                         int maxGap,
                         bool southHemisphere,
                         const std::string& temp_units,
                         int ndepth,
                         const std::vector<double>& depth,
                         const WriteOpts& wo) {
    int ncid;
    nc_check(nc_create(file_out.c_str(), NC_NETCDF4 | NC_CLOBBER, &ncid),
             "create " + file_out);

    bool has_depth = (ndepth > 1) && !depth.empty();

    int lon_dimid, lat_dimid, time_dimid, depth_dimid = -1;
    nc_check(nc_def_dim(ncid, "lon", nlon, &lon_dimid), "def dim lon");
    nc_check(nc_def_dim(ncid, "lat", nlat, &lat_dimid), "def dim lat");
    nc_check(nc_def_dim(ncid, "time", ntime, &time_dimid), "def dim time");
    if (has_depth) {
        nc_check(nc_def_dim(ncid, "depth", ndepth, &depth_dimid), "def dim depth");
    }

    int lon_varid, lat_varid, time_varid, depth_varid = -1;
    nc_check(nc_def_var(ncid, "lon", NC_DOUBLE, 1, &lon_dimid, &lon_varid), "def var lon");
    nc_check(nc_def_var(ncid, "lat", NC_DOUBLE, 1, &lat_dimid, &lat_varid), "def var lat");
    nc_check(nc_def_var(ncid, "time", NC_DOUBLE, 1, &time_dimid, &time_varid), "def var time");
    nc_put_att_text(ncid, lon_varid, "units", 12, "degrees_east");
    nc_put_att_text(ncid, lon_varid, "axis", 1, "X");
    nc_put_att_text(ncid, lat_varid, "units", 13, "degrees_north");
    nc_put_att_text(ncid, lat_varid, "axis", 1, "Y");
    if (has_depth) {
        nc_check(nc_def_var(ncid, "depth", NC_DOUBLE, 1, &depth_dimid, &depth_varid), "def var depth");
        nc_put_att_text(ncid, depth_varid, "units", 1, "m");
        nc_put_att_text(ncid, depth_varid, "positive", 4, "down");
        nc_put_att_text(ncid, depth_varid, "axis", 1, "Z");
        nc_put_att_text(ncid, depth_varid, "standard_name", 5, "depth");
    }
    // Time axis as "days since 1970-01-01" (jd 2440588), derived from the
    // Julian-day vector so it works identically for single- and multi-file
    // inputs (whose raw time units may differ).
    const char* time_units = "days since 1970-01-01";
    const char* time_calendar = "standard";
    nc_put_att_text(ncid, time_varid, "units", strlen(time_units), time_units);
    nc_put_att_text(ncid, time_varid, "calendar", strlen(time_calendar), time_calendar);
    nc_put_att_text(ncid, time_varid, "axis", 1, "T");

    // Data variables: [lon, lat, time] (3D) or [lon, lat, depth, time] (4D),
    // mirroring write_clim_netcdf()'s [lon, lat, depth, doy] layout.
    int dims3[3] = {lon_dimid, lat_dimid, time_dimid};
    int dims4[4] = {lon_dimid, lat_dimid, depth_dimid, time_dimid};
    int ndims_data = has_depth ? 4 : 3;
    int* dims_data = has_depth ? dims4 : dims3;

    auto def_var = [&](const std::string& name, const char* long_name, nc_type type,
                       bool units) -> int {
        int vid;
        nc_check(nc_def_var(ncid, name.c_str(), type, ndims_data, dims_data, &vid), name);
        nc_put_att_text(ncid, vid, "long_name", strlen(long_name), long_name);
        if (units) nc_put_att_text(ncid, vid, "units", temp_units.size(), temp_units.c_str());
        def_deflate(ncid, vid, wo);
        return vid;
    };
    const bool several = pctile.size() > 1;
    // Variables of one analysis: with several, each has the suffix of its
    // percentile and records its percentile and direction
    auto def_own = [&](const std::string& name, const char* long_name, nc_type type, bool units,
                       size_t k) {
        int vid = def_var(several ? name + pctile_suffix(pctile[k]) : name, long_name, type, units);
        if (!several) return;
        nc_put_att_double(ncid, vid, "pctile", NC_DOUBLE, 1, &pctile[k]);
        int cs = coldSpells[k] ? 1 : 0;
        nc_put_att_int(ncid, vid, "coldSpells", NC_INT, 1, &cs);
    };
    auto def_intensity = [&]() {
        if (!a.intensity) return;
        const bool packed = a.intensity_decimals >= 0;
        int vid = def_var("intensity", "temperature anomaly (temp - seas)",
                          packed ? NC_INT : NC_FLOAT, true);
        if (!packed) return;
        double scale = std::pow(10.0, -a.intensity_decimals);
        nc_put_att_double(ncid, vid, "scale_factor", NC_DOUBLE, 1, &scale);
        int fill = NC_FILL_INT;
        nc_put_att_int(ncid, vid, "_FillValue", NC_INT, 1, &fill);
    };

    if (a.temp) def_var("temp", "sea water temperature", NC_FLOAT, true);
    if (a.seas) def_var("seas", "seasonal climatology", NC_FLOAT, true);
    if (several) def_intensity();
    for (size_t k = 0; k < pctile.size(); ++k) {
        if (a.thresh) def_own("thresh", "threshold climatology", NC_FLOAT, true, k);
        if (a.threshCriterion)
            def_own("threshCriterion", "temperature exceeds threshold (1=yes)", NC_BYTE, false, k);
        if (a.durationCriterion)
            def_own("durationCriterion", "within a run of at least minDuration days (1=yes)",
                    NC_BYTE, false, k);
        if (a.event) def_own("event", "day within a detected event (1=yes)", NC_BYTE, false, k);
        if (a.event_no)
            def_own("event_no", "event number within pixel (0=none)", NC_INT, false, k);
        if (!several) def_intensity();
        if (a.category)
            def_own("category", "daily Hobday category (0=none, 1=I ... 4=IV)", NC_BYTE, false, k);
    }

    nc_put_att_text(ncid, NC_GLOBAL, "source_file", source_file.size(), source_file.c_str());
    nc_put_att_text(ncid, NC_GLOBAL, "climatology_file", clim_file.size(), clim_file.c_str());
    nc_put_att_int(ncid, NC_GLOBAL, "minDuration", NC_INT, 1, &minDuration);
    nc_put_att_int(ncid, NC_GLOBAL, "maxGap", NC_INT, 1, &maxGap);
    std::vector<int> cs(coldSpells.begin(), coldSpells.end());
    nc_put_att_int(ncid, NC_GLOBAL, "coldSpells", NC_INT, cs.size(), cs.data());
    if (!is_na(pctile[0]))
        nc_put_att_double(ncid, NC_GLOBAL, "pctile", NC_DOUBLE, pctile.size(), pctile.data());
    const char* conv = "CF-1.8";
    nc_put_att_text(ncid, NC_GLOBAL, "Conventions", 6, conv);
    const char* created_by = "heatwave3";
    nc_put_att_text(ncid, NC_GLOBAL, "created_by", 9, created_by);
    const char* hemi = southHemisphere ? "south" : "north";
    nc_put_att_text(ncid, NC_GLOBAL, "hemisphere", strlen(hemi), hemi);
    nc_put_att_text(ncid, NC_GLOBAL, "hw3_product", product.size(), product.c_str());

    nc_check(nc_enddef(ncid), "enddef");

    nc_check(nc_put_var_double(ncid, lon_varid, lon.data()), "put lon");
    nc_check(nc_put_var_double(ncid, lat_varid, lat.data()), "put lat");
    if (has_depth) {
        nc_check(nc_put_var_double(ncid, depth_varid, depth.data()), "put depth");
    }
    std::vector<double> time_vals(ntime);
    for (int t = 0; t < ntime; ++t)
        time_vals[t] = static_cast<double>(time_days[t] - 2440588);  // jd -> days since 1970
    nc_check(nc_put_var_double(ncid, time_varid, time_vals.data()), "put time");

    nc_check(nc_close(ncid), "close " + file_out);
}

void write_daily_data(const std::string& file, const DailyArrays& a,
                      const std::string& suffix, bool shared, const WriteOpts& wo) {
    // The arrays are pixel-major [lon][lat][depth][time] (or [lon][lat][time]
    // when ndepth == 1), exactly the declared dimension order, so they are
    // written directly. temp is stored as NC_FLOAT (NaN stays NaN -> NA).
    std::vector<ChunkSrc> srcs;
    auto add = [&](const std::string& name, const void* data, ChunkSrc::Kind kind) {
        if (data) srcs.push_back({name, data, kind});
    };
    if (shared) {
        add("temp", a.temp, ChunkSrc::DOUBLE);
        add("seas", a.seas, ChunkSrc::FLOAT);
        add("intensity", a.intensity,
            a.intensity_decimals >= 0 ? ChunkSrc::INT : ChunkSrc::FLOAT);
    }
    add("thresh" + suffix, a.thresh, ChunkSrc::FLOAT);
    add("threshCriterion" + suffix, a.threshCriterion, ChunkSrc::SCHAR);
    add("durationCriterion" + suffix, a.durationCriterion, ChunkSrc::SCHAR);
    add("event" + suffix, a.event, ChunkSrc::SCHAR);
    add("event_no" + suffix, a.event_no, ChunkSrc::INT);
    add("category" + suffix, a.category, ChunkSrc::SCHAR);

    std::vector<GridPut> grid;
    int ncid;
    nc_check(nc_open(file.c_str(), NC_WRITE, &ncid), "open " + file);
    for (const auto& c : srcs) {
        int vid;
        nc_check(nc_inq_varid(ncid, c.name.c_str(), &vid), "inq " + c.name);
        grid.push_back({vid, c});
    }
    put_gridded_and_close(ncid, file, grid, wo);
}

// ---- Streaming hyperslab subset of a gridded product ----

// The variables of a per-day file that belong to one of several analyses
// ("category_p90", ...), in file order
static std::vector<std::string> per_analysis_vars(int ncid) {
    std::vector<std::string> out;
    int nvars;
    nc_check(nc_inq_nvars(ncid, &nvars), "inq nvars");
    for (int v = 0; v < nvars; ++v) {
        char vn[NC_MAX_NAME + 1];
        nc_check(nc_inq_varname(ncid, v, vn), "inq varname");
        double p = att_scalar(ncid, v, "pctile");
        std::string name = vn;
        if (is_na(p)) continue;
        std::string suffix = pctile_suffix(p);
        if (name.size() > suffix.size() &&
            name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0)
            out.push_back(name);
    }
    return out;
}

SubsetResult read_subset_netcdf(const std::string& file,
                                const std::vector<double>& lon_range,
                                const std::vector<double>& lat_range,
                                const std::vector<int>& t_jd_range,
                                const std::vector<double>& depth_range,
                                const std::vector<std::string>& vars,
                                int max_rows) {
    int ncid;
    nc_check(nc_open(file.c_str(), NC_NOWRITE, &ncid), "open " + file);

    std::string product;
    nc_get_att_str(ncid, NC_GLOBAL, "hw3_product", product);

    auto has_dim = [&](const char* name) {
        int d; return nc_inq_dimid(ncid, name, &d) == NC_NOERR;
    };
    if (product.empty()) {
        if (has_dim("event")) product = "events";
        else if (has_dim("doy")) product = "climatology";
        else if (has_dim("time")) product = "daily";
    }
    if (product == "events") {
        nc_close(ncid);
        throw std::runtime_error("read_subset_netcdf: events are subset in R, not via hyperslab.");
    }
    bool is_clim = (product == "climatology");
    bool has_depth = has_dim("depth");
    const char* third_dim = is_clim ? "doy" : "time";

    auto get_dimlen = [&](const char* name) -> size_t {
        int d; nc_check(nc_inq_dimid(ncid, name, &d), std::string("dim ") + name);
        size_t n; nc_check(nc_inq_dimlen(ncid, d, &n), std::string("dimlen ") + name);
        return n;
    };
    size_t nlon = get_dimlen("lon");
    size_t nlat = get_dimlen("lat");
    size_t n3   = get_dimlen(third_dim);
    size_t ndepth = has_depth ? get_dimlen("depth") : 1;

    std::vector<double> lon(nlon), lat(nlat);
    int vid_lon, vid_lat;
    nc_check(nc_inq_varid(ncid, "lon", &vid_lon), "inq lon");
    nc_check(nc_inq_varid(ncid, "lat", &vid_lat), "inq lat");
    nc_check(nc_get_var_double(ncid, vid_lon, lon.data()), "get lon");
    nc_check(nc_get_var_double(ncid, vid_lat, lat.data()), "get lat");

    std::vector<double> depth(ndepth, 0.0);
    if (has_depth) {
        int vid_d; nc_check(nc_inq_varid(ncid, "depth", &vid_d), "inq depth");
        nc_check(nc_get_var_double(ncid, vid_d, depth.data()), "get depth");
    }

    // Third coordinate values: DOY 1..366 for climatology, else Julian Days.
    std::vector<int> third_vals(n3);
    if (is_clim) {
        for (size_t k = 0; k < n3; ++k) third_vals[k] = static_cast<int>(k) + 1;
    } else {
        int vid_t; nc_check(nc_inq_varid(ncid, "time", &vid_t), "inq time");
        std::vector<double> traw(n3);
        nc_check(nc_get_var_double(ncid, vid_t, traw.data()), "get time");
        std::string tunits, tcal;
        nc_get_att_str(ncid, vid_t, "units", tunits);
        nc_get_att_str(ncid, vid_t, "calendar", tcal);
        if (tcal.empty()) tcal = "standard";
        parse_cf_time(tunits, tcal, traw, third_vals);
    }

    // Contiguous index window from a monotonic coordinate and [min,max].
    auto coord_window = [](const std::vector<double>& c,
                           const std::vector<double>& rng,
                           int& i0, int& i1) {
        int n = static_cast<int>(c.size());
        if (rng.size() != 2) { i0 = 0; i1 = n - 1; return; }
        double lo = std::min(rng[0], rng[1]), hi = std::max(rng[0], rng[1]);
        i0 = n; i1 = -1;
        for (int i = 0; i < n; ++i) {
            if (c[i] >= lo && c[i] <= hi) { if (i < i0) i0 = i; if (i > i1) i1 = i; }
        }
    };

    int li0, li1, lj0, lj1;
    coord_window(lon, lon_range, li0, li1);
    coord_window(lat, lat_range, lj0, lj1);

    int dk0 = 0, dk1 = static_cast<int>(ndepth) - 1;
    if (has_depth) {
        coord_window(depth, depth_range, dk0, dk1);
    } else if (!depth_range.empty()) {
        nc_close(ncid);
        throw std::runtime_error("depth_range was given but this " + product +
                                 " file has no depth dimension.");
    }

    int t0 = 0, t1 = static_cast<int>(n3) - 1;
    if (!is_clim && t_jd_range.size() == 2) {
        int lo = std::min(t_jd_range[0], t_jd_range[1]);
        int hi = std::max(t_jd_range[0], t_jd_range[1]);
        t0 = static_cast<int>(n3); t1 = -1;
        for (int k = 0; k < static_cast<int>(n3); ++k) {
            if (third_vals[k] >= lo && third_vals[k] <= hi) {
                if (k < t0) t0 = k;
                if (k > t1) t1 = k;
            }
        }
    }

    // Candidate data variables per product (read those that are present).
    std::vector<std::string> clim_vars = {"seas"};
    if (is_clim) for (const auto& t : clim_thresholds(ncid)) clim_vars.push_back(t.name);
    clim_vars.push_back("var");
    std::vector<std::string> avail = is_clim
        ? clim_vars
        : std::vector<std::string>{"temp", "seas", "thresh", "intensity",
                                    "threshCriterion", "durationCriterion",
                                    "event", "event_no", "category"};
    std::vector<std::string> present;
    for (const auto& nm : avail) {
        int v; if (nc_inq_varid(ncid, nm.c_str(), &v) == NC_NOERR) present.push_back(nm);
    }
    if (!is_clim) for (const auto& nm : per_analysis_vars(ncid)) present.push_back(nm);
    std::vector<std::string> wanted = vars.empty() ? present : vars;
    for (const auto& w : wanted) {
        if (std::find(present.begin(), present.end(), w) == present.end()) {
            std::string avs;
            for (size_t i = 0; i < present.size(); ++i)
                avs += (i ? ", " : "") + present[i];
            nc_close(ncid);
            throw std::runtime_error("Variable '" + w + "' is not in this " + product +
                                     " file. Available: " + avs);
        }
    }

    // Empty window (no overlap) -> return a zero-row result.
    bool empty = (li1 < li0) || (lj1 < lj0) || (dk1 < dk0) || (t1 < t0);
    int nlon_sub = empty ? 0 : (li1 - li0 + 1);
    int nlat_sub = empty ? 0 : (lj1 - lj0 + 1);
    int ndepth_sub = empty ? 0 : (dk1 - dk0 + 1);
    int n3_sub   = empty ? 0 : (t1 - t0 + 1);

    // Row cap: limit how many longitude columns we read.
    int nlon_read = nlon_sub;
    if (!empty && max_rows >= 0) {
        long long per = static_cast<long long>(nlat_sub) * ndepth_sub * n3_sub; // rows per lon column
        if (per > 0) {
            long long lon_need = (static_cast<long long>(max_rows) + per - 1) / per;
            if (lon_need < nlon_read) nlon_read = std::max(1, static_cast<int>(lon_need));
        }
    }

    // Hyperslab dims: [lon, lat, third] (3D) or [lon, lat, depth, third] (4D),
    // matching the on-disk layout written by write_clim_netcdf()/
    // create_daily_netcdf(). nc_get_vara_*() infers dimensionality from the
    // variable itself, so a 3D variable only reads start/count[0..2] -- the
    // reassignment below folds the unused depth slot out of the way for that
    // case rather than needing a separate 3-vs-4-element code path.
    SubsetResult res;
    if (!empty) {
        size_t start[4] = {static_cast<size_t>(li0), static_cast<size_t>(lj0),
                           static_cast<size_t>(dk0), static_cast<size_t>(t0)};
        size_t count[4] = {static_cast<size_t>(nlon_read),
                           static_cast<size_t>(nlat_sub),
                           static_cast<size_t>(ndepth_sub),
                           static_cast<size_t>(n3_sub)};
        if (!has_depth) { start[2] = start[3]; count[2] = count[3]; }
        size_t slab = static_cast<size_t>(nlon_read) * nlat_sub * ndepth_sub * n3_sub;
        for (const auto& w : wanted) {
            int vid; nc_check(nc_inq_varid(ncid, w.c_str(), &vid), "inq " + w);
            nc_type vt; nc_check(nc_inq_vartype(ncid, vid, &vt), "type " + w);
            SubsetVar sv;
            sv.name = w;
            bool packed = nc_inq_att(ncid, vid, "scale_factor", nullptr, nullptr) == NC_NOERR ||
                          nc_inq_att(ncid, vid, "add_offset", nullptr, nullptr) == NC_NOERR;
            if (vt == NC_FLOAT || vt == NC_DOUBLE || packed) {
                sv.dbl.resize(slab);
                get_real(ncid, vid, start, count, sv.dbl.data(), slab, Unpack::DECIMAL,
                         "get " + w);
            } else if (vt == NC_INT) {
                sv.is_double = false;
                sv.intg.resize(slab);
                nc_check(nc_get_vara_int(ncid, vid, start, count, sv.intg.data()), "get " + w);
            } else { // NC_BYTE flags
                std::vector<signed char> b(slab);
                nc_check(nc_get_vara_schar(ncid, vid, start, count, b.data()), "get " + w);
                sv.is_double = false;
                sv.intg.assign(b.begin(), b.end());
            }
            res.data.push_back(std::move(sv));
        }
    }
    nc_close(ncid);

    for (int i = 0; i < nlon_read; ++i) res.lon.push_back(lon[li0 + i]);
    for (int j = 0; j < nlat_sub; ++j)  res.lat.push_back(lat[lj0 + j]);
    for (int d = 0; d < ndepth_sub; ++d) res.depth.push_back(depth[dk0 + d]);
    for (int k = 0; k < n3_sub; ++k)    res.third.push_back(third_vals[t0 + k]);

    res.product = product;
    res.has_depth = has_depth;
    res.third_name = is_clim ? "doy" : "t";
    res.nlon = nlon_read;
    res.nlat = nlat_sub;
    res.ndepth = ndepth_sub;
    res.n3 = n3_sub;
    return res;
}

// ---- Lightweight product metadata (attrs + dim lengths only) ----

FileMeta read_file_meta(const std::string& file) {
    FileMeta m;
    int ncid;
    nc_check(nc_open(file.c_str(), NC_NOWRITE, &ncid), "open " + file);

    nc_get_att_str(ncid, NC_GLOBAL, "hw3_product", m.product);

    auto dimlen = [&](const char* name, size_t& out) -> bool {
        int did;
        if (nc_inq_dimid(ncid, name, &did) != NC_NOERR) return false;
        return nc_inq_dimlen(ncid, did, &out) == NC_NOERR;
    };

    size_t nlon = 0, nlat = 0, ndoy = 0, ntime = 0, nevent = 0, ndepth = 1;
    bool has_event = dimlen("event", nevent);
    bool has_doy = dimlen("doy", ndoy);
    bool has_time = dimlen("time", ntime);
    dimlen("lon", nlon);
    dimlen("lat", nlat);
    // Depth-resolved climatology (ts2clm3(depth_range=...)): fold into nrows.
    size_t depth_dimlen;
    if (dimlen("depth", depth_dimlen)) ndepth = depth_dimlen;

    // Infer product for files written before the hw3_product attribute existed.
    if (m.product.empty()) {
        if (has_event) m.product = "events";
        else if (has_doy) m.product = "climatology";
        else if (has_time) m.product = "daily";
    }

    if (m.product == "events") {
        m.n3 = static_cast<int>(nevent);
        m.nrows = static_cast<long long>(nevent);
    } else if (m.product == "climatology") {
        m.nlon = static_cast<int>(nlon);
        m.nlat = static_cast<int>(nlat);
        m.n3 = static_cast<int>(ndoy);
        m.nrows = static_cast<long long>(nlon) * nlat * ndepth * ndoy;
    } else { // daily / protoevents
        m.nlon = static_cast<int>(nlon);
        m.nlat = static_cast<int>(nlat);
        m.n3 = static_cast<int>(ntime);
        m.nrows = static_cast<long long>(nlon) * nlat * ndepth * ntime;
    }

    nc_close(ncid);
    return m;
}

// ---- Read per-day NetCDF ----

DailyData read_daily_netcdf(const std::string& daily_file) {
    DailyData dd;
    int ncid;
    nc_check(nc_open(daily_file.c_str(), NC_NOWRITE, &ncid), "open " + daily_file);

    int lon_dimid, lat_dimid, time_dimid;
    nc_check(nc_inq_dimid(ncid, "lon", &lon_dimid), "inq dim lon");
    nc_check(nc_inq_dimid(ncid, "lat", &lat_dimid), "inq dim lat");
    nc_check(nc_inq_dimid(ncid, "time", &time_dimid), "inq dim time");

    size_t nlon, nlat, ntime;
    nc_check(nc_inq_dimlen(ncid, lon_dimid, &nlon), "inq nlon");
    nc_check(nc_inq_dimlen(ncid, lat_dimid, &nlat), "inq nlat");
    nc_check(nc_inq_dimlen(ncid, time_dimid, &ntime), "inq ntime");
    dd.nlon = static_cast<int>(nlon);
    dd.nlat = static_cast<int>(nlat);
    dd.ntime = static_cast<int>(ntime);

    int lon_varid, lat_varid, time_varid;
    nc_check(nc_inq_varid(ncid, "lon", &lon_varid), "inq lon");
    nc_check(nc_inq_varid(ncid, "lat", &lat_varid), "inq lat");
    nc_check(nc_inq_varid(ncid, "time", &time_varid), "inq time");

    dd.lon.resize(nlon);
    dd.lat.resize(nlat);
    nc_check(nc_get_var_double(ncid, lon_varid, dd.lon.data()), "get lon");
    nc_check(nc_get_var_double(ncid, lat_varid, dd.lat.data()), "get lat");

    // Optional depth dimension (depth-resolved daily/protoevents, written
    // with ndepth > 1). Absent in ordinary 3D files.
    int depth_dimid;
    if (nc_inq_dimid(ncid, "depth", &depth_dimid) == NC_NOERR) {
        size_t ndepth;
        nc_check(nc_inq_dimlen(ncid, depth_dimid, &ndepth), "inq ndepth");
        dd.ndepth = static_cast<int>(ndepth);
        int depth_varid;
        nc_check(nc_inq_varid(ncid, "depth", &depth_varid), "inq depth");
        dd.depth.resize(ndepth);
        nc_check(nc_get_var_double(ncid, depth_varid, dd.depth.data()), "get depth");
    }

    std::vector<double> time_raw(ntime);
    nc_check(nc_get_var_double(ncid, time_varid, time_raw.data()), "get time");
    std::string tunits, tcal;
    nc_get_att_str(ncid, time_varid, "units", tunits);
    nc_get_att_str(ncid, time_varid, "calendar", tcal);
    if (tcal.empty()) tcal = "standard";
    parse_cf_time(tunits, tcal, time_raw, dd.time_jd);

    size_t total = nlon * nlat * static_cast<size_t>(dd.ndepth) * ntime;
    auto rd_f = [&](const char* name, std::vector<double>& v) {
        int vid;
        if (nc_inq_varid(ncid, name, &vid) == NC_NOERR) {
            v.resize(total);
            get_real(ncid, vid, nullptr, nullptr, v.data(), total, Unpack::DECIMAL,
                     std::string("get ") + name);
        }
    };
    auto rd_b = [&](const char* name, std::vector<signed char>& v) {
        int vid;
        if (nc_inq_varid(ncid, name, &vid) == NC_NOERR) {
            v.resize(total);
            nc_check(nc_get_var_schar(ncid, vid, v.data()), std::string("get ") + name);
        }
    };
    auto rd_i = [&](const char* name, std::vector<int>& v) {
        int vid;
        if (nc_inq_varid(ncid, name, &vid) == NC_NOERR) {
            v.resize(total);
            nc_check(nc_get_var_int(ncid, vid, v.data()), std::string("get ") + name);
        }
    };

    rd_f("temp", dd.temp);
    rd_f("seas", dd.seas);
    rd_f("thresh", dd.thresh);
    rd_f("intensity", dd.intensity);
    rd_b("threshCriterion", dd.threshCriterion);
    rd_b("durationCriterion", dd.durationCriterion);
    rd_b("event", dd.event);
    rd_b("category", dd.category);
    rd_i("event_no", dd.event_no);

    for (const auto& name : per_analysis_vars(ncid)) {
        int vid;
        nc_type type;
        nc_check(nc_inq_varid(ncid, name.c_str(), &vid), "inq " + name);
        nc_check(nc_inq_vartype(ncid, vid, &type), "type " + name);
        SubsetVar sv;
        sv.name = name;
        sv.is_double = type == NC_FLOAT || type == NC_DOUBLE;
        if (sv.is_double) {
            rd_f(name.c_str(), sv.dbl);
        } else {
            rd_i(name.c_str(), sv.intg);
        }
        dd.per_analysis.push_back(std::move(sv));
    }

    nc_close(ncid);
    return dd;
}

// ---- Read and merge multiple daily NetCDF files ----

GridData read_sst_multi_netcdf(const std::vector<std::string>& files,
                               const std::string& var_name,
                               const SubsetSpec& subset,
                               bool skip_bad_files) {
    if (files.empty()) {
        throw std::runtime_error("No files provided to read_sst_multi_netcdf");
    }

    // Grid and metadata of the first usable file
    std::string read_var_name = var_name;
    size_t first_file = 0;
    GridData result;
    for (;; ++first_file) {
        if (first_file == files.size()) {
            throw std::runtime_error("No readable files provided to read_sst_multi_netcdf");
        }
        try {
            std::string file_var_name = read_var_name;
            if (file_var_name.empty()) {
                file_var_name = detect_sst_variable(files[first_file]);
            }
            SstFile f;
            open_sst(files[first_file], file_var_name, subset, f);
            read_var_name = file_var_name;
            result = std::move(f.gd);
            break;
        } catch (const std::exception& e) {
            if (!skip_bad_files) {
                throw;
            }
            hw3::err() << "Warning: failed to read " << files[first_file]
                        << ": " << e.what() << ", skipping" << std::endl;
        }
    }
    const size_t npixels = static_cast<size_t>(result.nlon) * result.nlat * result.ndepth;

    // Time steps of each file. Files of one step each (daily files) are taken
    // to be so, not checked, as opening thousands of files twice can be slow;
    // a file that proves longer starts the reading again with the true lengths.
    std::vector<size_t> len(files.size(), 1);
    bool all_single = result.ntime == 1;
    std::vector<int> jd;        // Julian Day of each column read
    std::vector<char> ok;       // whether the column holds data
    size_t stride = 0;

    for (bool done = false; !done;) {
        if (!all_single) {
            for (size_t i = first_file; i < files.size(); ++i) {
                try {
                    SstFile f;
                    open_sst(files[i], read_var_name, subset, f);
                    len[i] = f.gd.ntime;
                } catch (const std::exception&) {
                    if (!skip_bad_files) throw;
                    len[i] = 0;  // reported when it fails again below
                }
            }
        }
        stride = 0;
        for (size_t i = first_file; i < files.size(); ++i) stride += len[i];
        std::vector<double>().swap(result.sst);
        result.sst.resize(npixels * stride);
        jd.assign(stride, 0);
        ok.assign(stride, 0);

        // Read each file straight into its columns
        done = true;
        size_t col = 0;
        for (size_t i = first_file; i < files.size(); col += len[i], ++i) {
            try {
                SstFile f;
                open_sst(files[i], read_var_name, subset, f);
                const GridData& gd = f.gd;

                // Verify spatial (and depth) grid matches
                if (gd.nlon != result.nlon || gd.nlat != result.nlat ||
                    gd.ndepth != result.ndepth) {
                    std::string msg = "Grid mismatch in " + files[i] +
                        " (" + std::to_string(gd.nlon) + "x" + std::to_string(gd.nlat) +
                        "x" + std::to_string(gd.ndepth) +
                        " vs " + std::to_string(result.nlon) + "x" + std::to_string(result.nlat) +
                        "x" + std::to_string(result.ndepth) + ")";
                    if (skip_bad_files) {
                        hw3::err() << "Warning: " << msg << ", skipping" << std::endl;
                        continue;
                    }
                    throw std::runtime_error(msg);
                }
                if (static_cast<size_t>(gd.ntime) != len[i]) {
                    if (!all_single) {
                        throw std::runtime_error(files[i] + " changed while being read");
                    }
                    all_single = done = false;
                    break;
                }

                read_sst_data(f, result.sst.data() + col, stride);
                for (size_t t = 0; t < len[i]; ++t) {
                    jd[col + t] = gd.time_days[t];
                    ok[col + t] = 1;
                }
            } catch (const std::exception& e) {
                if (!skip_bad_files) throw;
                hw3::err() << "Warning: failed to read " << files[i]
                            << ": " << e.what() << ", skipping" << std::endl;
            }
        }
    }

    // Columns to keep, by date; of duplicate dates the first read
    std::vector<size_t> keep;
    for (size_t c = 0; c < stride; ++c) if (ok[c]) keep.push_back(c);
    if (keep.empty()) {
        throw std::runtime_error("No readable files provided to read_sst_multi_netcdf");
    }
    std::stable_sort(keep.begin(), keep.end(),
                     [&](size_t a, size_t b) { return jd[a] < jd[b]; });
    keep.erase(std::unique(keep.begin(), keep.end(),
                           [&](size_t a, size_t b) { return jd[a] == jd[b]; }),
               keep.end());

    // Reorder and close up the columns in place, pixel by pixel (already in
    // order when the files are complete and passed by date)
    const size_t ntime = keep.size();
    if (ntime != stride || !std::is_sorted(keep.begin(), keep.end())) {
        std::vector<double> series(ntime);
        for (size_t px = 0; px < npixels; ++px) {
            const double* src = result.sst.data() + px * stride;
            for (size_t t = 0; t < ntime; ++t) series[t] = src[keep[t]];
            std::copy(series.begin(), series.end(), result.sst.begin() + px * ntime);
        }
        result.sst.resize(npixels * ntime);
    }

    result.ntime = static_cast<int>(ntime);
    result.time_raw.clear();
    result.time_days.resize(ntime);
    for (size_t t = 0; t < ntime; ++t) result.time_days[t] = jd[keep[t]];

    return result;
}

} // namespace hw3
