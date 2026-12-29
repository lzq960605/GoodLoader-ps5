// Numbers, money, places and names of an en-US system.
#include <stdlib.h>

#include "win.h"

namespace vp {
namespace pe {
namespace {

constexpr uint32_t kEnglish = 0x409, kUnitedStates = 244, kErrBadFlags = 1004;

int put(const wchar_t* s, int n, wchar_t* out, int cap) { // n with the end
    if (!cap) return n;
    if (cap < n || !out) return answer(false, kErrTooSmall);
    memcpy(out, s, static_cast<size_t>(n) * sizeof *s);
    return n;
}
int put(const char* s, wchar_t* out, int cap) {
    wchar_t w[96];
    int n = 0;
    while (s[n]) w[n] = static_cast<wchar_t>(s[n]), n++;
    w[n] = 0;
    return put(w, n + 1, out, cap);
}

struct NumberFormat { uint32_t digits, leading_zero, grouping; const wchar_t *decimal, *thousand; uint32_t negative; };
struct CurrencyFormat { uint32_t digits, leading_zero, grouping; const wchar_t *decimal, *thousand; uint32_t negative, positive; const wchar_t* symbol; };

struct Out {
    wchar_t text[256];
    int n = 0;
    void add(wchar_t c) { if (n < 255) text[n++] = c; }
    void add(const wchar_t* s) { while (s && *s) add(*s++); }
};
// "-1234.567" as a grouped number with so many decimals, without its sign. Returns false for a text that is no number.
bool number(const wchar_t* in, uint32_t digits, uint32_t leading_zero, uint32_t grouping, const wchar_t* decimal, const wchar_t* thousand, bool* negative, Out* out) {
    char whole[128], part[16];
    int w = 0, p = 0;
    *negative = *in == '-';
    if (*negative) in++;
    for (; *in >= '0' && *in <= '9'; in++)
        if (w < 120 && (w || *in != '0')) whole[++w] = static_cast<char>(*in);
    if (*in == '.')
        for (in++; *in >= '0' && *in <= '9'; in++)
            if (p < 10) part[p++] = static_cast<char>(*in);
    if (*in || digits > 9) return false;
    while (p < 10) part[p++] = '0';
    whole[0] = '0';
    bool carry = part[digits] >= '5';
    for (int i = static_cast<int>(digits) - 1; carry && i >= 0; i--) carry = part[i] == '9', part[i] = carry ? '0' : part[i] + 1;
    for (int i = w; carry && i >= 0; i--) carry = whole[i] == '9', whole[i] = carry ? '0' : whole[i] + 1;
    const char* first = whole[0] != '0' ? whole : whole + 1;
    const int count = static_cast<int>(whole + w + 1 - first);
    bool zero = !count;
    for (uint32_t i = 0; i < digits; i++) zero = zero && part[i] == '0';
    if (zero) *negative = false;
    if (!count && leading_zero) out->add(L'0');
    // grouping 3 is 123,456,789; 32 is 12,34,56,789
    const int near = grouping >= 10 ? static_cast<int>(grouping / 10) : static_cast<int>(grouping), far = grouping >= 10 ? static_cast<int>(grouping % 10) : near;
    for (int i = 0; i < count; i++) {
        const int left = count - i;
        if (i && near && (left == near || (far && left > near && (left - near) % far == 0))) out->add(thousand);
        out->add(static_cast<wchar_t>(first[i]));
    }
    if (digits) out->add(decimal);
    for (uint32_t i = 0; i < digits; i++) out->add(static_cast<wchar_t>(part[i]));
    return true;
}
int finish(const Out& o, wchar_t* out, int cap) {
    wchar_t all[256];
    memcpy(all, o.text, sizeof all);
    all[o.n] = 0;
    return put(all, o.n + 1, out, cap);
}
int number_format(const wchar_t* value, const NumberFormat* f, wchar_t* out, int cap) {
    const NumberFormat usual = {2, 1, 3, L".", L",", 1};
    if (!value || cap < 0) return answer(false, kErrBadParameter);
    if (!f) f = &usual;
    Out body, all;
    bool negative;
    if (f->negative > 4 || !number(value, f->digits, f->leading_zero, f->grouping, f->decimal, f->thousand, &negative, &body)) return answer(false, kErrBadParameter);
    body.text[body.n] = 0;
    static const wchar_t* const kBefore[] = {L"(", L"-", L"- ", L"", L""};
    static const wchar_t* const kAfter[] = {L")", L"", L"", L"-", L" -"};
    all.add(negative ? kBefore[f->negative] : L"");
    all.add(body.text);
    all.add(negative ? kAfter[f->negative] : L"");
    return finish(all, out, cap);
}
int GetNumberFormatW(uint32_t, uint32_t, const wchar_t* value, const NumberFormat* f, wchar_t* out, int cap) { return number_format(value, f, out, cap); }
int GetNumberFormatEx(const wchar_t*, uint32_t, const wchar_t* value, const NumberFormat* f, wchar_t* out, int cap) { return number_format(value, f, out, cap); }
int currency_format(const wchar_t* value, const CurrencyFormat* f, wchar_t* out, int cap) {
    const CurrencyFormat usual = {2, 1, 3, L".", L",", 0, 0, L"$"};
    if (!value || cap < 0) return answer(false, kErrBadParameter);
    if (!f) f = &usual;
    Out body, all;
    bool negative;
    if (f->positive > 3 || f->negative > 15 || !number(value, f->digits, f->leading_zero, f->grouping, f->decimal, f->thousand, &negative, &body)) return answer(false, kErrBadParameter);
    body.text[body.n] = 0;
    // LOCALE_ICURRENCY and LOCALE_INEGCURR: n the number, $ the symbol
    static const char* const kPositive[] = {"$n", "n$", "$ n", "n $"};
    static const char* const kNegative[] = {"($n)", "-$n", "$-n", "$n-", "(n$)", "-n$", "n-$", "n$-", "-n $", "-$ n", "n $-", "$ n-", "$ -n", "n- $", "($ n)", "(n $)"};
    for (const char* p = negative ? kNegative[f->negative] : kPositive[f->positive]; *p; p++) {
        if (*p == 'n') all.add(body.text);
        else if (*p == '$') all.add(f->symbol);
        else all.add(static_cast<wchar_t>(*p));
    }
    return finish(all, out, cap);
}
int GetCurrencyFormatW(uint32_t, uint32_t, const wchar_t* value, const CurrencyFormat* f, wchar_t* out, int cap) { return currency_format(value, f, out, cap); }
int GetCurrencyFormatEx(const wchar_t*, uint32_t, const wchar_t* value, const CurrencyFormat* f, wchar_t* out, int cap) { return currency_format(value, f, out, cap); }

// shortcut: there are no Unicode tables here, so a text is normal when it has nothing to compose or take apart; other texts are refused.
bool normal(int form, const wchar_t* s, int n) {
    const uint32_t most = form == 1 ? 0x2ff : form == 2 ? 0xbf : 0x7f; // forms C, D, KC and KD
    for (int i = 0; i < n; i++)
        if (static_cast<uint16_t>(s[i]) > most) return false;
    return true;
}
bool form_of(int form) { return form == 1 || form == 2 || form == 5 || form == 6; }
int length_with_end(const wchar_t* s) {
    int n = 0;
    while (s[n]) n++;
    return n + 1;
}
int NormalizeString(int form, const wchar_t* s, int n, wchar_t* out, int cap) {
    if (!form_of(form) || !s || n < -1 || cap < 0) return set_error(kErrBadParameter), 0;
    if (n < 0) n = length_with_end(s);
    if (!normal(form, s, n)) return set_error(kErrNotSupported), 0;
    return set_error(kErrNone), put(s, n, out, cap);
}
int IsNormalizedString(int form, const wchar_t* s, int n) {
    if (!form_of(form) || !s || n < -1) return answer(false, kErrBadParameter);
    if (n < 0) n = length_with_end(s);
    return normal(form, s, n) ? answer(true, 0) : answer(false, kErrNotSupported);
}
int FoldStringW(uint32_t how, const wchar_t* s, int n, wchar_t* out, int cap) {
    constexpr uint32_t kZone = 0x10, kDigits = 0x80;
    if (!s || !n || cap < 0) return answer(false, kErrBadParameter);
    if (!how || (how & ~(kZone | kDigits))) return answer(false, kErrBadFlags);
    if (n < 0) n = length_with_end(s);
    if (!cap) return n;
    if (cap < n || !out) return answer(false, kErrTooSmall);
    for (int i = 0; i < n; i++) {
        uint32_t c = static_cast<uint16_t>(s[i]);
        if ((how & kZone) && c >= 0xff01 && c <= 0xff5e) c -= 0xfee0; // the wide forms of ASCII
        if ((how & kDigits) && (c == 0xb2 || c == 0xb3)) c = '0' + c - 0xb0;
        out[i] = static_cast<wchar_t>(c);
    }
    return n;
}

// shortcut: names with letters outside ASCII would need punycode; they are refused.
int idn(const wchar_t* s, int n, wchar_t* out, int cap) {
    constexpr uint32_t kErrInvalidName = 123;
    if (!s || !n || cap < 0) return answer(false, kErrBadParameter);
    if (n < 0) n = length_with_end(s);
    for (int i = 0; i < n; i++)
        if (static_cast<uint16_t>(s[i]) > 0x7f) return answer(false, kErrInvalidName);
    return put(s, n, out, cap);
}
int IdnToAscii(uint32_t, const wchar_t* s, int n, wchar_t* out, int cap) { return idn(s, n, out, cap); }
int IdnToUnicode(uint32_t, const wchar_t* s, int n, wchar_t* out, int cap) { return idn(s, n, out, cap); }

const char* geo(uint32_t what) {
    switch (what) {
    case 1: return "244";                 // nation
    case 2: return "39.45";               // latitude
    case 3: return "-98.908";             // longitude
    case 4: return "US";
    case 5: return "USA";
    case 8: return "United States";
    case 9: return "United States of America";
    case 12: return "840";
    case 13: return "USD";
    case 14: return "$";
    default: return nullptr;
    }
}
int GetGeoInfoW(uint32_t id, uint32_t what, wchar_t* out, int cap, uint16_t) {
    const char* const s = id == kUnitedStates ? geo(what) : nullptr;
    return s ? put(s, out, cap) : answer(false, kErrBadParameter);
}
int GetGeoInfoEx(const wchar_t* place, uint32_t what, wchar_t* out, int cap) {
    const bool us = place && (place[0] | 32) == 'u' && (place[1] | 32) == 's' && !place[2];
    const char* const s = us ? geo(what) : nullptr;
    return s ? put(s, out, cap) : answer(false, kErrBadParameter);
}
uint32_t GetUserGeoID(uint32_t) { return kUnitedStates; }
int GetUserDefaultGeoName(wchar_t* out, int cap) { return put("US", out, cap); }

int GetSystemDefaultLocaleName(wchar_t* out, int cap) { return put("en-US", out, cap); }
int ResolveLocaleName(const wchar_t* name, wchar_t* out, int cap) {
    if (!name) return put("en-US", out, cap);
    const bool english = (name[0] | 32) == 'e' && (name[1] | 32) == 'n' && (!name[2] || name[2] == '-');
    return put(english ? "en-US" : "", out, cap);
}
uint32_t g_thread_locale = kEnglish;
uint32_t GetThreadLocale() { return g_thread_locale; }
int SetThreadLocale(uint32_t id) { return id == kEnglish || id == 0x400 || id == 0x800 || !id ? (g_thread_locale = kEnglish, 1) : answer(false, kErrBadParameter); }
uint16_t language() { return kEnglish; }

const Row kRows[] = {
    VP_ROW(GetNumberFormatW), VP_ROW(GetNumberFormatEx), VP_ROW(GetCurrencyFormatW), VP_ROW(GetCurrencyFormatEx), VP_ROW(NormalizeString),
    VP_ROW(IsNormalizedString), VP_ROW(FoldStringW), VP_ROW(IdnToAscii), VP_ROW(IdnToUnicode), VP_ROW(GetGeoInfoW), VP_ROW(GetGeoInfoEx),
    VP_ROW(GetUserGeoID), VP_ROW(GetUserDefaultGeoName), VP_ROW(GetSystemDefaultLocaleName), VP_ROW(ResolveLocaleName),
    VP_ROW(GetThreadLocale), VP_ROW(SetThreadLocale), VP_ROW_AS("GetSystemDefaultLangID", language), VP_ROW_AS("GetSystemDefaultUILanguage", language),
};
const Table kTable = table_of(kRows);

}

const Table* format_table() { return &kTable; }

}
}
