// Date/time helpers from yt_dlp/utils/_utils.py:
// extract_timezone / parse_iso8601 / unified_strdate / unified_timestamp /
// date_formats / timeconvert / datetime_from_str / date_from_str /
// datetime_add_months / datetime_round / DateRange / formatSeconds /
// timetuple_from_msec / strftime_or_none.
// Dates are civil (year,month,day,hour,min,sec) converted with the
// days-from-civil algorithm, so no local timezone is involved.
#pragma once
#include <optional>
#include <string>
#include <vector>

namespace ytdlp {

// Civil date/time broken down; month 1-12, microsecond 0-999999.
struct DateTime {
    int year = 1970, month = 1, day = 1, hour = 0, minute = 0, second = 0, microsecond = 0;
    long long to_unix() const;  // seconds since epoch, UTC
    static DateTime from_unix(long long t);
    bool operator==(const DateTime& o) const {
        return year == o.year && month == o.month && day == o.day && hour == o.hour &&
               minute == o.minute && second == o.second && microsecond == o.microsecond;
    }
};

struct TimezoneResult { long long offset_seconds = 0; std::string rest; bool found = false; };
// Returns (offset, date_str with the tz stripped). default_offset used when
// no tz is present and default is given (Python: default=NO_DEFAULT means
// "no default" -> offset 0 but found=false; here pass has_default=false).
TimezoneResult extract_timezone(const std::string& date_str, bool has_default = false,
                                long long default_offset_seconds = 0);

std::optional<long long> parse_iso8601(const std::string& date_str, char delimiter = 'T',
                                       std::optional<long long> timezone_seconds = std::nullopt);
std::vector<std::string> date_formats(bool day_first = true);
std::optional<std::string> unified_strdate(const std::string& date_str, bool day_first = true);
std::optional<long long> unified_timestamp(const std::string& date_str, bool day_first = true,
                                           long long tz_offset_hours = 0);
std::optional<long long> timeconvert(const std::string& timestr);
DateTime datetime_from_str(const std::string& date_str, const std::string& precision = "auto",
                           const std::string& format = "%Y%m%d",
                           std::optional<DateTime> now = std::nullopt);
std::optional<DateTime> date_from_str(const std::string& date_str, const std::string& format = "%Y%m%d",
                                      bool strict = false);
DateTime datetime_add_months(const DateTime& dt_, int months);
DateTime datetime_round(const DateTime& dt_, const std::string& precision = "day");
std::string format_seconds(double secs, const std::string& delim = ":", bool msec = false);
// Duration split (unbounded hours, like Python's timetuple_from_msec).
struct DurationTuple { long long hours, minutes, seconds, milliseconds; };
DurationTuple timetuple_from_msec(long long msec);
std::optional<std::string> strftime_or_none(long long timestamp, const std::string& date_format = "%Y%m%d",
                                            const std::string& def = "");
std::string strftime_dt(const DateTime& dt_, const std::string& fmt);

class DateRange {
public:
    DateRange(const std::string& start = "", const std::string& end = "");
    static DateRange day(const std::string& day);
    bool contains(const std::string& date) const;
    std::string str() const;
    bool operator==(const DateRange& o) const { return start_ == o.start_ && end_ == o.end_; }
    const std::string& start() const { return start_; }
    const std::string& end() const { return end_; }

private:
    std::string start_ = "00010101", end_ = "99991231";
};

int month_by_name(const std::string& name, const std::string& lang = "en");
std::optional<int> month_by_abbreviation(const std::string& abbrev);

}  // namespace ytdlp
