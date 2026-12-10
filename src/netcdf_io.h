#ifndef HEATWAVE3_NETCDF_IO_H
#define HEATWAVE3_NETCDF_IO_H

#include <string>
#include <vector>
#include "heatwave3_types.h"

namespace hw3 {

struct DimInfo {
    std::string name;
    size_t len;
    std::vector<double> values;
};

struct GridData {
    std::vector<double> lon;
    std::vector<double> lat;
    std::vector<double> time_raw;
    std::vector<int> time_days;
    std::string time_units;
    std::string time_calendar;
    std::string temp_units;
    int nlon;
    int nlat;
    int ntime;
    // Depth axis. ndepth == 1 and depth empty for ordinary 3D data or a
    // legacy single-level squeeze (SubsetSpec::depth_index); ndepth > 1 and
    // depth populated (metres) when a depth_min/depth_max range was read.
    int ndepth = 1;
    std::vector<double> depth;
    // [nlon * nlat * ndepth * ntime], pixel-major order: pixel =
    // (ilon * nlat + ilat) * ndepth + idepth. Reduces to the plain
    // ilon * nlat + ilat 3D layout when ndepth == 1.
    std::vector<double> sst;
};

struct ClimData {
    std::vector<double> lon;
    std::vector<double> lat;
    int nlon;
    int nlat;
    int ndoy;
    // See GridData::ndepth/depth.
    int ndepth = 1;
    std::vector<double> depth;
    std::vector<double> seas;   // [nlon * nlat * ndepth * 366]
    std::vector<double> thresh; // [nlon * nlat * ndepth * 366]
    std::vector<double> var;    // [nlon * nlat * ndepth * 366], may be empty
    double pctile = NA_DOUBLE;  // of thresh; NaN when the file does not record it
};

// One data variable from read_subset_netcdf(). Floating-point variables fill
// `dbl`; integer and byte-flag variables fill `intg` (is_double == false).
struct SubsetVar {
    std::string name;
    bool is_double = true;
    std::vector<double> dbl;
    std::vector<int> intg;
};

// Per-day, per-pixel output (protoEvent / daily). Variable vectors are filled
// only when present in the file; absent ones are left empty. All data vectors
// are [nlon * nlat * ndepth * ntime] in pixel-major ([lon][lat][depth][time])
// order, where pixel = (ilon * nlat + ilat) * ndepth + idepth -- see
// GridData::ndepth/depth. Reduces to the plain [lon][lat][time] layout when
// ndepth == 1 (ordinary 3D daily/protoevents, unchanged).
struct DailyData {
    std::vector<double> lon;
    std::vector<double> lat;
    std::vector<int> time_jd;          // Julian Day per time step
    int nlon = 0;
    int nlat = 0;
    int ntime = 0;
    int ndepth = 1;
    std::vector<double> depth;
    std::vector<double> temp;
    std::vector<double> seas;
    std::vector<double> thresh;
    std::vector<double> intensity;
    std::vector<signed char> threshCriterion;
    std::vector<signed char> durationCriterion;
    std::vector<signed char> event;
    std::vector<signed char> category;
    std::vector<int> event_no;
    // With several analyses: "category_p90", "event_p90", ..., in file order
    std::vector<SubsetVar> per_analysis;
};

// Result of read_subset_netcdf(): the subset coordinates plus the requested
// data variables, in request order.
struct SubsetResult {
    std::string product;
    std::vector<double> lon;
    std::vector<double> lat;
    bool has_depth = false;
    std::vector<double> depth;
    std::vector<int> third;          // DOY (climatology) or Julian Day
    std::string third_name;          // "doy" or "t"
    int nlon = 0;
    int nlat = 0;
    int ndepth = 0;
    int n3 = 0;
    std::vector<SubsetVar> data;     // empty when the window has no overlap
};

// Lightweight metadata for any heatwave3 product file (reads attributes and
// dimension lengths only, never the data arrays).
struct FileMeta {
    std::string product;   // "climatology" | "events" | "daily" | "protoevents"
    int nlon = 0;
    int nlat = 0;
    int n3 = 0;            // ndoy, ntime, or nevents depending on product
    long long nrows = 0;   // long-table row count
};

void nc_check(int status, const std::string& context);

FileMeta read_file_meta(const std::string& file);

GridData read_sst_netcdf(const std::string& file_in,
                         const std::string& var_name,
                         const SubsetSpec& subset);

std::string detect_sst_variable(const std::string& file_in);

void parse_cf_time(const std::string& units,
                   const std::string& calendar,
                   const std::vector<double>& time_raw,
                   std::vector<int>& julian_days);

// Output options shared by the writers: the zlib level of every data
// variable (0 = uncompressed, 1-9) and the threads used to compress gridded
// variables (0 = session default; see hw3_h5chunk.h).
struct WriteOpts {
    int compression = 1;
    int n_threads = 0;
};

// ndepth/depth: pass ndepth <= 1 (depth may be empty) for an ordinary 3D
// climatology file (unchanged schema). Pass ndepth > 1 with a matching
// `depth` coordinate (metres) to write a depth-resolved 4D climatology
// ([lon, lat, depth, doy] data variables plus a "depth" coordinate).
// thresh holds one threshold for each percentile in `pctile` (empty: not
// recorded); see ClimThreshold for their names in the file.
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
                       int ndepth = 1,
                       const std::vector<double>& depth = {},
                       const WriteOpts& wo = WriteOpts());

// event_depth: either empty (ordinary 3D events file, unchanged schema) or
// one value per event (metres), written as an optional "depth" variable on
// the event dimension.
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
                        const std::vector<double>& event_depth = {},
                        const WriteOpts& wo = WriteOpts(),
                        double pctile = NA_DOUBLE);

// Reads the lon/lat window of `region` (the whole grid by default; time and
// depth fields are ignored). Throws if seas/thresh/var are not stored as
// [lon, lat, doy] or [lon, lat, depth, doy]. `pctile` chooses the threshold;
// NaN takes the only one, and throws if the file holds several.
ClimData read_clim_netcdf(const std::string& clim_file,
                          const SubsetSpec& region = SubsetSpec(),
                          double pctile = NA_DOUBLE);

// The threshold variables of a climatology file, in file order: one called
// "thresh", or several called "thresh_p<pctile>", each with a "pctile"
// attribute. pctile is NaN when the file does not record it.
struct ClimThreshold {
    std::string name;
    double pctile;
};
std::vector<ClimThreshold> clim_thresholds(const std::string& clim_file);

EventData read_event_netcdf(const std::string& event_file);

// The data of one analysis in a per-day file. Every array is
// [nlon*nlat*ndepth*ntime] pixel-major; null omits the variable (this selects
// the protoEvent vs per-day variable sets).
struct DailyArrays {
    // Shared by every analysis of the file
    const double* temp = nullptr;
    const float* seas = nullptr;
    const void* intensity = nullptr;   // int32 if intensity_decimals >= 0, else float
    int intensity_decimals = -1;       // see pack_floats()
    // Of one analysis
    const float* thresh = nullptr;
    const signed char* threshCriterion = nullptr;
    const signed char* durationCriterion = nullptr;
    const signed char* event = nullptr;
    const int* event_no = nullptr;
    const signed char* category = nullptr;
};

// Converts n floats, in place, to the int32 that hold them exactly with the
// fewest decimals (0 to 9; NC_FILL_INT for NaN). Returns the number of
// decimals, or -1, leaving x unchanged, when none does.
int pack_floats(float* x, size_t n, int n_threads);

// Creates a per-day, per-pixel NetCDF ([lon, lat, time], or [lon, lat, depth,
// time] when ndepth > 1) with the variables present in `a` and the
// coordinates, but no data: see write_daily_data(). With several analyses
// (one element of pctile and coldSpells each), each has its own thresh,
// criteria, event, event_no and category, named "category_p90" etc. and with
// their percentile and direction as attributes. ndepth/depth follow the same
// convention as write_clim_netcdf().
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
                         const WriteOpts& wo);

// Stores the arrays of `a` in a file from create_daily_netcdf(): those of the
// analysis with the given variable-name suffix ("" when it is the only one,
// else pctile_suffix()), and the shared ones if `shared`.
void write_daily_data(const std::string& file, const DailyArrays& a,
                      const std::string& suffix, bool shared, const WriteOpts& wo);

// "_p90": ends the name of a variable that belongs to one of several percentiles
std::string pctile_suffix(double pctile);

DailyData read_daily_netcdf(const std::string& daily_file);

// Streaming hyperslab read of a gridded product (climatology / daily /
// protoevents). Reads only the requested lon/lat/depth/time index window and
// only the requested data variables. Empty range vectors mean "full extent";
// an empty `vars` means "all data variables present". `depth_range` is
// ignored (with a warning left to the R caller) for a file with no depth
// dimension; empty means "every depth level" for one that has it. `max_rows`
// (>= 0) caps the number of long-table rows by limiting how many longitude
// columns are read (<0 = no cap). Throws if the file is an events product
// (those are filtered by the language layer).
SubsetResult read_subset_netcdf(const std::string& file,
                                const std::vector<double>& lon_range,
                                const std::vector<double>& lat_range,
                                const std::vector<int>& t_jd_range,
                                const std::vector<double>& depth_range,
                                const std::vector<std::string>& vars,
                                int max_rows);

// Read and merge multiple daily NetCDF files into a single GridData
GridData read_sst_multi_netcdf(const std::vector<std::string>& files,
                               const std::string& var_name,
                               const SubsetSpec& subset,
                               bool skip_bad_files = false);

} // namespace hw3

#endif
