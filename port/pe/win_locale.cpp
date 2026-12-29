#include "host_api.h"
#include "vfs.h"
#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kEnglish = 0x409, kErrBadFlags = 1004;
const wchar_t kName[] = L"en-US";

int put(const char* s, wchar_t* out, int cap) {
    const int n = static_cast<int>(strlen(s)) + 1;
    if (!cap) return n;
    if (n > cap) return answer(false, kErrTooSmall);
    for (int i = 0; i < n; i++) out[i] = static_cast<wchar_t>(s[i]);
    return n;
}
int length_of(const wchar_t* s, int n) {
    if (n >= 0) return n;
    for (n = 0; s[n]; n++) {}
    return n;
}
uint32_t lowered(uint32_t c) { return (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7) ? c + 32 : c; }
int compare_text(uint32_t how, const wchar_t* a, int na, const wchar_t* b, int nb) {
    constexpr uint32_t kIgnoreCase = 1, kLinguisticIgnore = 0x10;
    constexpr int kLess = 1, kEqual = 2, kMore = 3;
    if (!a || !b) return answer(false, kErrBadParameter);
    na = length_of(a, na), nb = length_of(b, nb);
    int by_case = 0;
    for (int i = 0; i < na && i < nb; i++) {
        const uint32_t x = static_cast<uint16_t>(a[i]), y = static_cast<uint16_t>(b[i]);
        if (lowered(x) != lowered(y)) return lowered(x) < lowered(y) ? kLess : kMore;
        if (x != y && !by_case) by_case = x > y ? kLess : kMore;
    }
    if (na != nb) return na < nb ? kLess : kMore;
    return by_case && !(how & (kIgnoreCase | kLinguisticIgnore)) ? by_case : kEqual;
}
int CompareStringW(uint32_t, uint32_t how, const wchar_t* a, int na, const wchar_t* b, int nb) { return compare_text(how, a, na, b, nb); }
int CompareStringEx(const wchar_t*, uint32_t how, const wchar_t* a, int na, const wchar_t* b, int nb, void*, void*, int64_t) { return compare_text(how, a, na, b, nb); }
int lstrcmpiW(const wchar_t* a, const wchar_t* b) { return !a || !b ? (a != nullptr) - (b != nullptr) : compare_text(1, a, -1, b, -1) - 2; }

const char* info(uint32_t what) {
    switch (what & 0xffff) {
    case 0x01: return "0409";
    case 0x02: case 0x72: return "English (United States)";
    case 0x04: case 0x1001: return "English";
    case 0x03: return "ENU";
    case 0x06: case 0x1002: return "United States";
    case 0x0b: case 0x1004: return "65001";
    case 0x0c: return ",";
    case 0x0e: case 0x16: return ".";
    case 0x0f: case 0x17: return ",";
    case 0x10: case 0x18: return "3;0";
    case 0x11: case 0x19: return "2";
    case 0x14: return "$";
    case 0x1d: return "/";
    case 0x1e: return ":";
    case 0x1f: return "M/d/yyyy";
    case 0x20: return "dddd, MMMM d, yyyy";
    case 0x1003: return "h:mm:ss tt";
    case 0x28: return "AM";
    case 0x29: return "PM";
    case 0x50: return "";
    case 0x51: return "-";
    case 0x59: return "en";
    case 0x5a: return "US";
    case 0x5c: return "en-US";
    default: return nullptr;
    }
}
int locale_info(uint32_t what, wchar_t* out, int cap) {
    constexpr uint32_t kAsNumber = 0x20000000;
    const char* s = info(what);
    if (!s) return answer(false, kErrBadFlags);
    if (!(what & kAsNumber)) return put(s, out, cap);
    if (!cap) return 2;
    if (cap < 2) return answer(false, kErrTooSmall);
    const uint32_t base = (what & 0xffff) == 1 ? 16 : 10;
    uint32_t v = 0;
    for (; *s >= '0' && *s <= '9'; s++) v = v * base + static_cast<uint32_t>(*s - '0');
    memcpy(out, &v, sizeof v);
    return 2;
}
int GetLocaleInfoW(uint32_t, uint32_t what, wchar_t* out, int cap) { return locale_info(what, out, cap); }
int GetLocaleInfoEx(const wchar_t*, uint32_t what, wchar_t* out, int cap) { return locale_info(what, out, cap); }
int GetLocaleInfoA(uint32_t, uint32_t what, char* out, int cap) {
    const char* const s = info(what);
    if (!s) return answer(false, kErrBadFlags);
    const int n = static_cast<int>(strlen(s)) + 1;
    if (cap && n > cap) return answer(false, kErrTooSmall);
    if (cap) memcpy(out, s, static_cast<size_t>(n));
    return n;
}
int GetUserDefaultLocaleName(wchar_t* out, int cap) { return put("en-US", out, cap); }
int LCIDToLocaleName(uint32_t, wchar_t* out, int cap, uint32_t) { return put("en-US", out, cap); }
bool is_ours(const wchar_t* name) { return !name || !*name || compare_text(1, name, -1, kName, -1) == 2; }
uint32_t LocaleNameToLCID(const wchar_t* name, uint32_t) { return is_ours(name) ? kEnglish : (set_error(kErrBadParameter), 0); }
int IsValidLocaleName(const wchar_t* name) { return is_ours(name); }
uint32_t language() { return kEnglish; }
int EnumSystemLocalesW(MsFn<int, const wchar_t*> each, uint32_t) { return each ? each(L"00000409"), 1 : answer(false, kErrBadParameter); }
int EnumSystemLocalesEx(MsFn<int, const wchar_t*, uint32_t, int64_t> each, uint32_t, int64_t user, void*) { return each ? each(kName, 0, user), 1 : answer(false, kErrBadParameter); }

struct SystemTime { uint16_t year, month, week_day, day, hour, minute, second, ms; };
int64_t days_of(int64_t y, uint32_t m, uint32_t d) {
    y -= m <= 2;
    const int64_t era = y / 400;
    const uint32_t in = static_cast<uint32_t>(y - era * 400), month = m > 2 ? m - 3 : m + 9;
    return era * 146097 + in * 365 + in / 4 - in / 100 + (153 * month + 2) / 5 + d - 1 - 584694;
}
int SystemTimeToFileTime(const SystemTime* t, uint64_t* out) {
    if (!t || !out || t->year < 1601 || !t->month || t->month > 12 || !t->day || t->day > 31 || t->hour > 23 || t->minute > 59 || t->second > 59 || t->ms > 999) return answer(false, kErrBadParameter);
    const uint64_t seconds = static_cast<uint64_t>(days_of(t->year, t->month, t->day)) * 86400 + t->hour * 3600u + t->minute * 60u + t->second;
    return *out = (seconds * 1000 + t->ms) * 10000, 1;
}
SystemTime now() {
    static const auto local = reinterpret_cast<MsFn<void, SystemTime*>>(find_windows("GetLocalTime"));
    SystemTime t{};
    local(&t);
    return t;
}
void GetSystemTime(SystemTime* out) { *out = now(); }
int FileTimeToSystemTime(const uint64_t* in, SystemTime* out) {
    constexpr uint64_t kMs = 10000, kDay = 86400000;
    if (!in || !out || *in >> 63) return answer(false, kErrBadParameter);
    const uint64_t ms = *in / kMs, days = ms / kDay, since = days + 584694, era = since / 146097;
    const uint32_t left = static_cast<uint32_t>(ms % kDay), of_era = static_cast<uint32_t>(since % 146097), year = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146096) / 365;
    const uint32_t of_year = of_era - (365 * year + year / 4 - year / 100), m = (5 * of_year + 2) / 153, month = m < 10 ? m + 3 : m - 9;
    const auto s = [](uint64_t v) { return static_cast<uint16_t>(v); };
    return *out = {s(year + era * 400 + (month <= 2)), s(month), s((days + 1) % 7), s(of_year - (153 * m + 2) / 5 + 1), s(left / 3600000), s(left / 60000 % 60), s(left / 1000 % 60), s(left % 1000)}, 1;
}

// A time zone, with the rules a program may bring along. The console's own has no name to ask for and no offset: its clock is called UTC.
struct TimeZone { int32_t bias; wchar_t name[32]; SystemTime standard; int32_t standard_bias; wchar_t summer_name[32]; SystemTime summer; int32_t summer_bias; wchar_t key[128]; uint8_t fixed; };
static_assert(offsetof(TimeZone, key) == 172 && sizeof(TimeZone) == 432, "DYNAMIC_TIME_ZONE_INFORMATION");
const TimeZone kHere = {0, L"UTC", {}, 0, L"UTC", {}, 0, L"UTC", 0};
constexpr uint64_t kMinute = 600000000;
uint64_t turn_of(const SystemTime& rule, uint16_t year) { // when in that year, by the clock on the wall; year 0 = the n-th such week day of the month, 5 = the last
    SystemTime t = rule;
    uint64_t at = 0;
    if (rule.year) return SystemTimeToFileTime(&t, &at), at;
    const int64_t first = days_of(year, rule.month, 1), next = rule.month == 12 ? days_of(year + 1, 1, 1) : days_of(year, rule.month + 1u, 1);
    int64_t day = first + (rule.week_day - (first + 1) % 7 + 7) % 7 + (rule.day - 1) * 7;
    while (day >= next) day -= 7;
    return static_cast<uint64_t>(day * 1440 + rule.hour * 60 + rule.minute) * kMinute;
}
uint64_t shifted(uint64_t t, int64_t minutes) { return static_cast<uint64_t>(static_cast<int64_t>(t) + minutes * static_cast<int64_t>(kMinute)); }
int32_t bias_at(const TimeZone& z, uint64_t t, uint16_t year, bool utc) { // what to add to the wall's time for UTC; t is one of the two
    if (!z.standard.month || !z.summer.month) return z.bias;
    // each rule is written in the time that was valid until then
    const uint64_t on = shifted(turn_of(z.summer, year), utc ? z.bias + z.standard_bias : 0), off = shifted(turn_of(z.standard, year), utc ? z.bias + z.summer_bias : 0);
    const bool summer = on < off ? t >= on && t < off : t >= on || t < off;
    return z.bias + (summer ? z.summer_bias : z.standard_bias);
}
template <bool kUtc> int through_zone(const TimeZone* zone, const SystemTime* in, SystemTime* out) {
    uint64_t t;
    if (!SystemTimeToFileTime(in, &t)) return 0;
    const int32_t bias = bias_at(zone ? *zone : kHere, t, in->year, kUtc);
    t = shifted(t, kUtc ? -bias : bias);
    return FileTimeToSystemTime(&t, out);
}
int same_time(const uint64_t* in, uint64_t* out) { return *out = *in, 1; }
uint32_t GetTimeZoneInformation(void* out) { return memcpy(out, &kHere, offsetof(TimeZone, key)), 0; }
uint32_t no_more_zones() { return 259; }
int not_ours_to_set() { return answer(false, 1314); }
int FileTimeToDosDateTime(const uint64_t* in, uint16_t* date, uint16_t* time) {
    SystemTime t;
    if (!FileTimeToSystemTime(in, &t) || t.year < 1980 || t.year > 2107) return answer(false, kErrBadParameter);
    *date = static_cast<uint16_t>((t.year - 1980) << 9 | t.month << 5 | t.day), *time = static_cast<uint16_t>(t.hour << 11 | t.minute << 5 | t.second / 2);
    return 1;
}
int DosDateTimeToFileTime(uint16_t date, uint16_t time, uint64_t* out) {
    const SystemTime t = {static_cast<uint16_t>(1980 + (date >> 9)), static_cast<uint16_t>(date >> 5 & 15), 0, static_cast<uint16_t>(date & 31), static_cast<uint16_t>(time >> 11), static_cast<uint16_t>(time >> 5 & 63), static_cast<uint16_t>((time & 31) * 2), 0};
    return SystemTimeToFileTime(&t, out);
}

int format_time(const SystemTime* given, const wchar_t* pattern, const char* usual, wchar_t* out, int cap) {
    static const char* const kDays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char* const kMonths[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    const SystemTime t = given ? *given : now();
    char how[96], text[160];
    if (pattern) { if (WideCharToMultiByte(CP_UTF8, 0, pattern, -1, how, sizeof how, nullptr, nullptr) <= 0) return answer(false, kErrBadFlags); }
    else strcpy(how, usual);
    size_t n = 0;
    for (const char* p = how; *p && n + 16 < sizeof text;) {
        if (*p == '\'') {
            for (p++; *p && *p != '\'' && n + 16 < sizeof text; p++) text[n++] = *p;
            p += *p == '\'';
            continue;
        }
        int same = 1;
        while (p[same] == *p) same++;
        const int hour = t.hour % 12 ? t.hour % 12 : 12, wide = same > 1 ? 2 : 1;
        const auto number = [&](int v) { return snprintf(text + n, sizeof text - n, "%0*d", wide, v); };
        const auto word = [&](const char* s) { return snprintf(text + n, sizeof text - n, "%.*s", same > 3 ? 99 : 3, s); };
        int wrote = 0;
        switch (*p) {
        case 'd': wrote = same > 2 ? word(kDays[t.week_day % 7]) : number(t.day); break;
        case 'M': wrote = same > 2 ? word(kMonths[(t.month + 11) % 12]) : number(t.month); break;
        case 'y': wrote = same > 2 ? snprintf(text + n, sizeof text - n, "%04d", t.year) : number(t.year % 100); break;
        case 'h': wrote = number(hour); break;
        case 'H': wrote = number(t.hour); break;
        case 'm': wrote = number(t.minute); break;
        case 's': wrote = number(t.second); break;
        case 't': wrote = snprintf(text + n, sizeof text - n, "%.*s", wide, t.hour < 12 ? "AM" : "PM"); break;
        default: for (; wrote < same && n + 16 < sizeof text; wrote++) text[n + static_cast<size_t>(wrote)] = *p;
        }
        n += static_cast<size_t>(wrote), p += same;
    }
    text[n] = '\0';
    return put(text, out, cap);
}
constexpr uint32_t kLongDate = 2;
int GetDateFormatW(uint32_t, uint32_t how, const SystemTime* t, const wchar_t* pattern, wchar_t* out, int cap) {
    return format_time(t, pattern, how & kLongDate ? "dddd, MMMM d, yyyy" : "M/d/yyyy", out, cap);
}
int GetTimeFormatW(uint32_t, uint32_t, const SystemTime* t, const wchar_t* pattern, wchar_t* out, int cap) { return format_time(t, pattern, "h:mm:ss tt", out, cap); }
int GetDateFormatEx(const wchar_t*, uint32_t how, const SystemTime* t, const wchar_t* pattern, wchar_t* out, int cap, const wchar_t*) { return GetDateFormatW(0, how, t, pattern, out, cap); }
int GetTimeFormatEx(const wchar_t*, uint32_t how, const SystemTime* t, const wchar_t* pattern, wchar_t* out, int cap) { return GetTimeFormatW(0, how, t, pattern, out, cap); }

const Row kRows[] = {
    VP_ROW(CompareStringW), VP_ROW(CompareStringEx), VP_ROW(lstrcmpiW), VP_ROW(GetLocaleInfoW), VP_ROW(GetLocaleInfoEx), VP_ROW(GetLocaleInfoA),
    VP_ROW(GetUserDefaultLocaleName), VP_ROW(LCIDToLocaleName), VP_ROW(LocaleNameToLCID), VP_ROW(IsValidLocaleName),
    VP_ROW_AS("GetUserDefaultUILanguage", language), VP_ROW_AS("GetUserDefaultLangID", language), VP_ROW_AS("GetThreadUILanguage", language), VP_ROW_AS("SetThreadUILanguage", language), VP_ROW_AS("GetSystemDefaultLCID", language),
    VP_ROW(EnumSystemLocalesW), VP_ROW(EnumSystemLocalesEx), VP_ROW(SystemTimeToFileTime), VP_ROW(GetSystemTime),
    VP_ROW(FileTimeToSystemTime), VP_ROW_AS("SystemTimeToTzSpecificLocalTime", through_zone<true>), VP_ROW_AS("SystemTimeToTzSpecificLocalTimeEx", through_zone<true>), VP_ROW_AS("TzSpecificLocalTimeToSystemTime", through_zone<false>),
    VP_ROW_AS("TzSpecificLocalTimeToSystemTimeEx", through_zone<false>), VP_ROW_AS("FileTimeToLocalFileTime", same_time), VP_ROW_AS("LocalFileTimeToFileTime", same_time), VP_ROW(GetTimeZoneInformation),
    VP_ROW_AS("EnumDynamicTimeZoneInformation", no_more_zones), VP_ROW_AS("SetTimeZoneInformation", not_ours_to_set),
    VP_ROW(FileTimeToDosDateTime), VP_ROW(DosDateTimeToFileTime),
    VP_ROW(GetDateFormatW), VP_ROW(GetTimeFormatW), VP_ROW(GetDateFormatEx), VP_ROW(GetTimeFormatEx),
};
const Table kTable = table_of(kRows);

}

const Table* locale_table() { return &kTable; }

}
}
