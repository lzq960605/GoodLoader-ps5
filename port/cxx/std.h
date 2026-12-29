// The part of Microsoft's C++ library that lies in msvcp140.dll. Its names, the fields of its classes and the order of their virtual functions are what mods were
// compiled against, so they are fixed (the export names of the real library say them, build.sh checks them); what the functions do is written here.
// Mods built without a type of its own for wchar_t find the wide half under the names of unsigned short: tools/cxxnames.py gives it those as well.
// clang compiles this for Windows: throwing, type information and unwinding work as in any mod. What it needs from outside it imports like a mod does.
#pragma once

using size_t = decltype(sizeof 0);
using int16_t = short;
using int32_t = int;
using uint32_t = unsigned;
using int64_t = long long;
using uint64_t = unsigned long long;
using uintptr_t = unsigned long long;
constexpr int INT32_MAX = 0x7fffffff;

#ifndef API // tests/cxx takes this file as the header of a mod
#define API __declspec(dllexport)
#endif
#define FROM __declspec(dllimport)
#define static_check(...) static_assert(__VA_ARGS__, "the layout mods count on")

struct _Mbstatet { unsigned long _Wchar; unsigned short _Byte, _State; };
struct tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };
struct _iobuf;
struct lconv { const char *decimal_point, *thousands_sep, *grouping; };
struct _Ctypevec { unsigned _Page; const short* _Table; int _Delfl; wchar_t* _LocaleName; };
struct _Cvtvec { unsigned _Page, _Mbcurmax; int _Isclocale; unsigned char _Isleadbyte[32]; };
struct _Collvec { unsigned _Page; wchar_t* _LocaleName; };
static_check(sizeof(_Ctypevec) == 32 && sizeof(_Cvtvec) == 44 && sizeof(_Collvec) == 16);
struct __std_exception_data { const char* _What; bool _DoFree; };
class type_info {
public:
    virtual ~type_info();
    void* _Shown;
    char _Name[1];
};

extern "C" {
FROM void* malloc(size_t);
FROM void free(void*);
FROM void* memcpy(void*, const void*, size_t);
FROM void* memmove(void*, const void*, size_t);
FROM void* memset(void*, int, size_t);
FROM int memcmp(const void*, const void*, size_t);
FROM size_t strlen(const char*);
FROM size_t wcslen(const wchar_t*);
FROM int strcmp(const char*, const char*);
FROM int wcscmp(const wchar_t*, const wchar_t*);
FROM double strtod(const char*, char**);
FROM int tolower(int);
FROM int toupper(int);
FROM unsigned short towlower(unsigned short);
FROM unsigned short towupper(unsigned short);
FROM const short* __pctype_func();
FROM int _iswctype_l(unsigned short, unsigned short, void*);
FROM size_t strftime(char*, size_t, const char*, const tm*);
FROM const lconv* localeconv();
FROM const char* strerror(int);
FROM int __stdio_common_vsprintf(uint64_t options, char* out, size_t room, const char* format, void* locale, const void* args);
FROM _iobuf* __acrt_iob_func(unsigned);
FROM _iobuf* _wfopen(const wchar_t*, const wchar_t*);
FROM int fclose(_iobuf*);
FROM int fflush(_iobuf*);
FROM int fseek(_iobuf*, long, int);
FROM int fputc(int, _iobuf*);
FROM unsigned short fputwc(unsigned short, _iobuf*);
FROM size_t fwrite(const void*, size_t, size_t, _iobuf*);
FROM int MultiByteToWideChar(unsigned page, unsigned long flags, const char* in, int n, wchar_t* out, int room);
FROM int WideCharToMultiByte(unsigned page, unsigned long flags, const wchar_t* in, int n, char* out, int room, const char* other, int* used);
FROM void __std_exception_copy(const __std_exception_data* from, __std_exception_data* to);
FROM void __std_exception_destroy(__std_exception_data*);
}

void* operator new(size_t);
void operator delete(void*) noexcept;
void operator delete(void*, size_t) noexcept;
inline void* operator new(size_t, void* at) noexcept { return at; }

namespace std {

template <class T> T&& give(T& v) { return static_cast<T&&>(v); }
template <class T> void exchange(T& a, T& b) { T c = give(a); a = give(b); b = give(c); }
template <class T> T smaller(T a, T b) { return b < a ? b : a; }

// ---- exceptions (what is thrown is found again by the names of these classes)
class exception {
public:
    explicit exception(const char* what = nullptr) noexcept : _Data() { const __std_exception_data given = {what, true}; __std_exception_copy(&given, &_Data); }
    exception(const exception& o) noexcept : _Data() { __std_exception_copy(&o._Data, &_Data); }
    exception& operator=(const exception&) = delete;
    virtual ~exception() noexcept { __std_exception_destroy(&_Data); }
    virtual const char* what() const { return _Data._What ? _Data._What : "Unknown exception"; }

private:
    __std_exception_data _Data;
};
#define EXCEPTION(name, base, ...) class name : public base { public: using base::base; __VA_ARGS__ }
EXCEPTION(bad_alloc, exception, bad_alloc() noexcept : exception("bad allocation") {});
EXCEPTION(bad_cast, exception);
EXCEPTION(bad_typeid, exception);
EXCEPTION(__non_rtti_object, bad_typeid);
EXCEPTION(bad_function_call, exception, bad_function_call() noexcept : exception("bad function call") {});
EXCEPTION(logic_error, exception);
EXCEPTION(invalid_argument, logic_error);
EXCEPTION(length_error, logic_error);
EXCEPTION(out_of_range, logic_error);
EXCEPTION(runtime_error, exception);
EXCEPTION(overflow_error, runtime_error);

// std::string and std::wstring as a mod sees them: a short text lies inside, a long one in a block of the heap.
template <class C> class basic_text {
public:
    basic_text(const C* s, size_t n) : _Mysize(n), _Myres(kInside - 1) {
        C* to = _Buf;
        if (n >= kInside) to = _Ptr = static_cast<C*>(operator new((n + 1) * sizeof(C))), _Myres = n;
        memcpy(to, s, n * sizeof(C)), to[n] = 0;
    }
    basic_text(const basic_text& o) : basic_text(o.data(), o._Mysize) {}
    basic_text& operator=(const basic_text&) = delete;
    ~basic_text() {
        constexpr size_t kLarge = 4096; // the mod's allocator puts the true beginning in front of such a block
        if (_Myres >= kInside) free((_Myres + 1) * sizeof(C) >= kLarge ? reinterpret_cast<void**>(_Ptr)[-1] : _Ptr);
    }
    const C* data() const { return _Myres >= kInside ? _Ptr : _Buf; }
    size_t size() const { return _Mysize; }

private:
    static constexpr size_t kInside = 16 / sizeof(C);
    union { C _Buf[kInside]; C* _Ptr; };
    size_t _Mysize, _Myres;
};
using text = basic_text<char>;
static_check(sizeof(text) == 32 && sizeof(basic_text<wchar_t>) == 32);

class error_category;
class error_code { public: int _Myval; const error_category* _Mycat; };
class error_condition { public: int _Myval; const error_category* _Mycat; };
class error_category {
public:
    virtual ~error_category() noexcept {}
    virtual const char* name() const noexcept = 0;
    virtual text message(int) const = 0;
    virtual error_condition default_error_condition(int v) const noexcept { return {v, this}; }
    virtual bool equivalent(int v, const error_condition& c) const noexcept { return c._Mycat->_Addr == _Addr && c._Myval == v; }
    virtual bool equivalent(const error_code& c, int v) const noexcept { return c._Mycat->_Addr == _Addr && c._Myval == v; }

protected:
    explicit error_category(uintptr_t which) : _Addr(which) {}

private:
    uintptr_t _Addr; // which of the known ones: every module has its own object
};
class _System_error : public runtime_error {
protected:
    _System_error(const error_code& code, const char* what) : runtime_error(what), _Mycode(code) {}
    error_code _Mycode;
};
class system_error : public _System_error {
public:
    system_error(const error_code& code, const char* what) : _System_error(code, what) {}
};
error_code stream_error();

// ---- locales: there is one, "C" with UTF-8, but a mod may make its own with its own facets
enum _Uninitialized { _Noinit };
struct API _Crt_new_delete {};
template <class> class _Locbase {};

class API _Lockit { // threads take turns here, and nothing under it gives a turn away
public:
    _Lockit() : _Locktype(0) {}
    explicit _Lockit(int kind) : _Locktype(kind) {}
    ~_Lockit() {}
    static void _Lockit_ctor(int) {}
    static void _Lockit_dtor(int) {}

private:
    static void _Lockit_ctor(_Lockit*) {}
    static void _Lockit_ctor(_Lockit*, int) {}
    static void _Lockit_dtor(_Lockit*) {}
    int _Locktype;
};

template <class C> class _Yarn { // a text of its own
public:
    _Yarn() : _Myptr(nullptr), _Nul(0) {}
    _Yarn(const _Yarn& o) : _Myptr(nullptr), _Nul(0) { *this = o._Myptr; }
    _Yarn(const C* s) : _Myptr(nullptr), _Nul(0) { *this = s; }
    ~_Yarn() { _Tidy(); }
    _Yarn& operator=(const _Yarn& o) { return *this = o._Myptr; }
    _Yarn& operator=(const C* s) {
        if (_Myptr == s) return *this;
        _Tidy();
        if (!s) return *this;
        size_t n = 1;
        while (s[n - 1]) n++;
        if ((_Myptr = static_cast<C*>(malloc(n * sizeof(C))))) memcpy(_Myptr, s, n * sizeof(C));
        return *this;
    }
    bool empty() const { return !_Myptr; }
    bool _Empty() const { return !_Myptr; }
    const C* c_str() const { return _Myptr ? _Myptr : &_Nul; }
    const C* _C_str() const { return c_str(); }

private:
    void _Tidy() { free(_Myptr), _Myptr = nullptr; }
    C *_Myptr, _Nul;
};
static_check(sizeof(_Yarn<char>) == 16);

class API _Timevec { // the names of days and months, in the form strftime of the real runtime takes them: nobody here needs them
public:
    explicit _Timevec(void* p = nullptr) : _Timeptr(p) {}
    _Timevec(const _Timevec& o) : _Timeptr(o._Timeptr) { const_cast<_Timevec&>(o)._Timeptr = nullptr; }
    ~_Timevec() { free(_Timeptr); }
    _Timevec& operator=(const _Timevec& o) { exchange(_Timeptr, const_cast<_Timevec&>(o)._Timeptr); return *this; }
    void* _Getptr() const { return _Timeptr; }

private:
    void* _Timeptr;
};

class API _Locinfo { // what a locale of a given name is like
public:
    _Locinfo(const char* name = "C") : _Newlocname(name) {}
    _Locinfo(int, const char* name) : _Newlocname(name) {}
    ~_Locinfo() {}
    static void _Locinfo_ctor(_Locinfo* self, const char* name) { self->_Newlocname = name; }
    static void _Locinfo_ctor(_Locinfo* self, int, const char* name) { self->_Newlocname = name; }
    static void _Locinfo_dtor(_Locinfo*) {}
    static _Locinfo& _Locinfo_Addcats(_Locinfo* self, int, const char* name) { return self->_Newlocname = name, *self; }
    _Locinfo& _Addcats(int, const char* name) { return _Newlocname = name, *this; }
    const char* _Getname() const { return _Newlocname.c_str(); } // "*" would say that there is no such locale
    _Ctypevec _Getctype() const;
    _Cvtvec _Getcvt() const;
    _Collvec _Getcoll() const { return {}; }
    const lconv* _Getlconv() const { return localeconv(); }
    const char* _Getdays() const { return ":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday"; }
    const char* _Getmonths() const { return ":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September:Oct:October:Nov:November:Dec:December"; }
    const char* _Getfalse() const { return "false"; }
    const char* _Gettrue() const { return "true"; }
    const unsigned short* _W_Getdays() const { return reinterpret_cast<const unsigned short*>(L":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday"); }
    const unsigned short* _W_Getmonths() const { return reinterpret_cast<const unsigned short*>(L":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September:Oct:October:Nov:November:Dec:December"); }
    int _Getdateorder() const { return 2; } // month, day, year
    _Timevec _Gettnames() const { return _Timevec(); }
    _Timevec _W_Gettnames() const { return _Timevec(); }

private:
    _Lockit _Lock;
    _Yarn<char> _Days, _Months;
    _Yarn<wchar_t> _W_Days, _W_Months;
    _Yarn<char> _Oldlocname, _Newlocname;
};
static_check(sizeof(_Locinfo) == 104);

class API _Facet_base {
public:
    virtual ~_Facet_base() noexcept {}
    virtual void _Incref() noexcept = 0;
    virtual _Facet_base* _Decref() noexcept = 0;
};

class locale : public _Locbase<int>, public _Crt_new_delete {
public:
    class API id { // every kind of facet has one; the number is given when it is asked for first
    public:
        id(size_t v = 0) : _Id(v) {}
        id(const id&) = delete;
        id& operator=(const id&) = delete;
        operator size_t() { return _Id ? _Id : _Id = static_cast<size_t>(++_Id_cnt); }

    private:
        size_t _Id;
        static int _Id_cnt;
    };
    class API facet : public _Facet_base {
    public:
        static size_t _Getcat(const facet** = nullptr, const locale* = nullptr) { return ~size_t{0}; }
        void _Incref() noexcept override { _Myrefs++; }
        _Facet_base* _Decref() noexcept override { return --_Myrefs ? nullptr : this; }
        facet(const facet&) = delete;
        facet& operator=(const facet&) = delete;

    protected:
        explicit facet(size_t refs = 0) : _Myrefs(static_cast<unsigned long>(refs)) {}
        ~facet() noexcept override {}

    private:
        unsigned long _Myrefs;
    };
    class API _Locimp : public facet {
    protected:
        ~_Locimp() noexcept override;

    private:
        friend class locale;
        explicit _Locimp(bool transparent = false);
        _Locimp(const _Locimp&);
        void _Addfac(facet* f, size_t which) { _Locimp_Addfac(this, f, which); }
        static void _Locimp_ctor(_Locimp* self, const _Locimp& o) { self->take(o); }
        static void _Locimp_dtor(_Locimp* self) { self->drop(); }
        static void _Locimp_Addfac(_Locimp*, facet*, size_t);
        static _Locimp* _New_Locimp(bool transparent = false) { return new _Locimp(transparent); }
        static _Locimp* _New_Locimp(const _Locimp& o) { return new _Locimp(o); }
        static _Locimp* _Makeloc(const _Locinfo&, int, _Locimp* made, const locale*) { return made; } // use_facet makes what is not there
        static void _Makewloc(const _Locinfo&, int, _Locimp*, const locale*) {}
        static void _Makeushloc(const _Locinfo&, int, _Locimp*, const locale*) {}
        static void _Makexloc(const _Locinfo&, int, _Locimp*, const locale*) {}
        void take(const _Locimp&);
        void drop();
        static _Locimp* _Clocptr;
        facet** _Facetvec;
        size_t _Facetcount;
        int _Catmask;
        bool _Xparent;
        _Yarn<char> _Name;
    };
    locale(const locale& o) noexcept : _Ptr(o._Ptr) { _Ptr->_Incref(); }
    template <class F> locale(const locale& o, const F* f) : _Ptr(_Locimp::_New_Locimp(*o._Ptr)) { if (f) _Ptr->_Addfac(const_cast<F*>(f), F::id), _Ptr->_Catmask = 0, _Ptr->_Name = "*"; }
    ~locale() noexcept { if (_Ptr) delete _Ptr->_Decref(); }
    const locale& operator=(const locale& o) noexcept {
        if (_Ptr != o._Ptr) o._Ptr->_Incref(), delete _Ptr->_Decref(), _Ptr = o._Ptr;
        return *this;
    }
    locale() noexcept : _Ptr(_Init(true)) {}
    static API const locale& classic();
    static API locale empty();
    static API locale global(const locale&);
    const facet* _Getfacet(size_t which) const {
        const _Locimp* p = _Ptr;
        const facet* const found = which < p->_Facetcount ? p->_Facetvec[which] : nullptr;
        if (found || !p->_Xparent) return found;
        p = _Getgloballocale();
        return which < p->_Facetcount ? p->_Facetvec[which] : nullptr;
    }
    const char* _C_str() const { return _Ptr ? _Ptr->_Name.c_str() : ""; }

private:
    explicit locale(_Locimp* p) : _Ptr(p) {}
    static API _Locimp* _Init(bool counted = false);
    static API _Locimp* _Getgloballocale();
    static API void _Setgloballocale(void*);
    _Locimp* _Ptr;
};
static_check(sizeof(locale) == 16);

template <class F> struct _Facetptr { static const locale::facet* _Psave; };
template <class F> const locale::facet* _Facetptr<F>::_Psave = nullptr;
template <class F> const F& use_facet(const locale& where) {
    const locale::facet* found = where._Getfacet(F::id);
    if (!found && !_Facetptr<F>::_Psave) F::_Getcat(&_Facetptr<F>::_Psave, &where), const_cast<locale::facet*>(_Facetptr<F>::_Psave)->_Incref();
    return static_cast<const F&>(found ? *found : *_Facetptr<F>::_Psave);
}

struct API ctype_base : locale::facet {
    enum { upper = 1, lower = 2, digit = 4, space = 8, punct = 0x10, cntrl = 0x20, blank = 0x40, xdigit = 0x80, alpha = 0x103, alnum = alpha | digit, graph = alnum | punct, print = graph | blank };
    explicit ctype_base(size_t refs = 0) : facet(refs) {}
    ~ctype_base() noexcept override {}
};
enum { _X_CTYPE = 2, _X_NUMERIC = 4, _X_TIME = 5 };
template <class C> class ctype : public ctype_base { // of wchar_t
public:
    using _Elem = C;
    bool is(short what, C c) const { return do_is(what, c); }
    const C* is(const C* s, const C* end, short* out) const { return do_is(s, end, out); }
    const C* scan_is(short what, const C* s, const C* end) const { return do_scan_is(what, s, end); }
    const C* scan_not(short what, const C* s, const C* end) const { return do_scan_not(what, s, end); }
    C tolower(C c) const { return do_tolower(c); }
    const C* tolower(C* s, const C* end) const { return do_tolower(s, end); }
    C toupper(C c) const { return do_toupper(c); }
    const C* toupper(C* s, const C* end) const { return do_toupper(s, end); }
    C widen(char c) const { return do_widen(c); }
    const char* widen(const char* s, const char* end, C* to) const { return do_widen(s, end, to); }
    char narrow(C c, char other = 0) const { return do_narrow(c, other); }
    const C* narrow(const C* s, const C* end, char other, char* to) const { return do_narrow(s, end, other, to); }
    static locale::id id;
    explicit ctype(size_t refs = 0) : ctype_base(refs) { _Init(_Locinfo()); }
    ctype(const _Locinfo& l, size_t refs = 0) : ctype_base(refs) { _Init(l); }
    static size_t _Getcat(const locale::facet** out = nullptr, const locale* = nullptr) { if (out && !*out) *out = new ctype; return _X_CTYPE; }

protected:
    void _Init(const _Locinfo& l) { _Ctype = l._Getctype(), _Cvt = l._Getcvt(); }
    C _Dowiden(char c) const { return static_cast<unsigned char>(c); }
    char _Donarrow(C c, char other) const { return c < 0x80 ? static_cast<char>(c) : other; }
    ~ctype() noexcept override {}
    virtual bool do_is(short what, C c) const { return _iswctype_l(c, static_cast<unsigned short>(what), nullptr); }
    virtual const C* do_is(const C* s, const C* end, short* out) const { for (; s != end; s++) *out++ = static_cast<short>(_iswctype_l(*s, 0x1ff, nullptr)); return s; }
    virtual const C* do_scan_is(short what, const C* s, const C* end) const { while (s != end && !is(what, *s)) s++; return s; }
    virtual const C* do_scan_not(short what, const C* s, const C* end) const { while (s != end && is(what, *s)) s++; return s; }
    virtual C do_tolower(C c) const { return ::towlower(c); }
    virtual const C* do_tolower(C* s, const C* end) const { for (; s != end; s++) *s = ::towlower(*s); return s; }
    virtual C do_toupper(C c) const { return ::towupper(c); }
    virtual const C* do_toupper(C* s, const C* end) const { for (; s != end; s++) *s = ::towupper(*s); return s; }
    virtual C do_widen(char c) const { return _Dowiden(c); }
    virtual const char* do_widen(const char* s, const char* end, C* to) const { for (; s != end; s++) *to++ = _Dowiden(*s); return s; }
    virtual char do_narrow(C c, char other) const { return _Donarrow(c, other); }
    virtual const C* do_narrow(const C* s, const C* end, char other, char* to) const { for (; s != end; s++) *to++ = _Donarrow(*s, other); return s; }

private:
    _Ctypevec _Ctype;
    _Cvtvec _Cvt;
};
template <class C> locale::id ctype<C>::id;
template <> class API ctype<char> : public ctype_base {
public:
    using _Elem = char;
    bool is(short what, char c) const { return _Ctype._Table[static_cast<unsigned char>(c)] & what; }
    const char* is(const char* s, const char* end, short* out) const { for (; s != end; s++) *out++ = _Ctype._Table[static_cast<unsigned char>(*s)]; return s; }
    const char* scan_is(short what, const char* s, const char* end) const { while (s != end && !is(what, *s)) s++; return s; }
    const char* scan_not(short what, const char* s, const char* end) const { while (s != end && is(what, *s)) s++; return s; }
    char tolower(char c) const { return do_tolower(c); }
    const char* tolower(char* s, const char* end) const { return do_tolower(s, end); }
    char toupper(char c) const { return do_toupper(c); }
    const char* toupper(char* s, const char* end) const { return do_toupper(s, end); }
    char widen(char c) const { return do_widen(c); }
    const char* widen(const char* s, const char* end, char* to) const { return do_widen(s, end, to); }
    char narrow(char c, char other = 0) const { return do_narrow(c, other); }
    const char* narrow(const char* s, const char* end, char other, char* to) const { return do_narrow(s, end, other, to); }
    static locale::id id;
    explicit ctype(const short* table = nullptr, bool = false, size_t refs = 0) : ctype_base(refs) { _Init(_Locinfo()); if (table) _Ctype._Table = table; }
    ctype(const _Locinfo& l, size_t refs = 0) : ctype_base(refs) { _Init(l); }
    static size_t _Getcat(const locale::facet** out = nullptr, const locale* = nullptr) { if (out && !*out) *out = new ctype; return _X_CTYPE; }
    const short* table() const { return _Ctype._Table; }
    static const short* classic_table() { return __pctype_func(); }
    static const size_t table_size = 256;

protected:
    void _Init(const _Locinfo& l) { _Ctype = l._Getctype(); }
    void _Tidy() {}
    ~ctype() noexcept override {}
    virtual char do_tolower(char c) const { return static_cast<char>(::tolower(static_cast<unsigned char>(c))); }
    virtual const char* do_tolower(char* s, const char* end) const { for (; s != end; s++) *s = static_cast<char>(::tolower(static_cast<unsigned char>(*s))); return s; }
    virtual char do_toupper(char c) const { return static_cast<char>(::toupper(static_cast<unsigned char>(c))); }
    virtual const char* do_toupper(char* s, const char* end) const { for (; s != end; s++) *s = static_cast<char>(::toupper(static_cast<unsigned char>(*s))); return s; }
    virtual char do_widen(char c) const { return c; }
    virtual const char* do_widen(const char* s, const char* end, char* to) const { memcpy(to, s, static_cast<size_t>(end - s)); return end; }
    virtual char do_narrow(char c, char) const { return c; }
    virtual const char* do_narrow(const char* s, const char* end, char, char* to) const { memcpy(to, s, static_cast<size_t>(end - s)); return end; }

private:
    _Ctypevec _Ctype;
};
static_check(sizeof(ctype<char>) == 48);
static_check(sizeof(ctype<wchar_t>) == 96);

class API codecvt_base : public locale::facet {
public:
    enum { ok, partial, error, noconv };
    explicit codecvt_base(size_t refs = 0) : facet(refs) {}
    bool always_noconv() const noexcept { return do_always_noconv(); }
    int max_length() const noexcept { return do_max_length(); }
    int encoding() const noexcept { return do_encoding(); }
    ~codecvt_base() noexcept override {}

protected:
    virtual bool do_always_noconv() const noexcept { return true; }
    virtual int do_max_length() const noexcept { return 1; }
    virtual int do_encoding() const noexcept { return 1; }
};
template <class C, class B, class S> class codecvt;
enum _Codecvt_mode { _Consume_header = 4, _Generate_header = 2 };
constexpr unsigned long kLastLetter = 0x10ffff;
template <class C> struct _Codecvt_how { // of wchar_t
    _Cvtvec _Cvt;
    void set(unsigned long, int) { _Cvt = _Locinfo()._Getcvt(); }
    static unsigned long most() { return kLastLetter; }
    static int mode() { return 0; }
};
template <> struct _Codecvt_how<char16_t> {
    unsigned long _Maxcode;
    int _Mode;
    void set(unsigned long most, int mode) { _Maxcode = most, _Mode = mode; }
    unsigned long most() const { return _Maxcode; }
    int mode() const { return _Mode; }
};
template <> struct _Codecvt_how<char32_t> : _Codecvt_how<char16_t> {};
template <> class API codecvt<char, char, _Mbstatet> : public codecvt_base {
public:
    int in(_Mbstatet& st, const char* s, const char* end, const char*& mid, char* to, char* to_end, char*& to_mid) const { return do_in(st, s, end, mid, to, to_end, to_mid); }
    int out(_Mbstatet& st, const char* s, const char* end, const char*& mid, char* to, char* to_end, char*& to_mid) const { return do_out(st, s, end, mid, to, to_end, to_mid); }
    int unshift(_Mbstatet& st, char* to, char* to_end, char*& to_mid) const { return do_unshift(st, to, to_end, to_mid); }
    int length(_Mbstatet& st, const char* s, const char* end, size_t n) const { return do_length(st, s, end, n); }
    static locale::id id;
    explicit codecvt(size_t refs = 0) : codecvt_base(refs) {}
    codecvt(const _Locinfo&, size_t refs = 0) : codecvt_base(refs) {}
    static size_t _Getcat(const locale::facet** out = nullptr, const locale* = nullptr) { if (out && !*out) *out = new codecvt; return _X_CTYPE; }

protected:
    void _Init(const _Locinfo&) {}
    ~codecvt() noexcept override {}
    bool do_always_noconv() const noexcept override { return true; }
    virtual int do_in(_Mbstatet&, const char* s, const char*, const char*& mid, char* to, char*, char*& to_mid) const { return mid = s, to_mid = to, noconv; }
    virtual int do_out(_Mbstatet&, const char* s, const char*, const char*& mid, char* to, char*, char*& to_mid) const { return mid = s, to_mid = to, noconv; }
    virtual int do_unshift(_Mbstatet&, char* to, char*, char*& to_mid) const { return to_mid = to, noconv; }
    virtual int do_length(_Mbstatet&, const char* s, const char* end, size_t n) const { return static_cast<int>(smaller(n, static_cast<size_t>(end - s))); }
};
template <class C, class B, class S> class codecvt : public codecvt_base { // UTF-16 or UTF-32 inside, UTF-8 outside
public:
    int in(_Mbstatet& st, const char* s, const char* end, const char*& mid, C* to, C* to_end, C*& to_mid) const { return do_in(st, s, end, mid, to, to_end, to_mid); }
    int out(_Mbstatet& st, const C* s, const C* end, const C*& mid, char* to, char* to_end, char*& to_mid) const { return do_out(st, s, end, mid, to, to_end, to_mid); }
    int unshift(_Mbstatet& st, char* to, char* to_end, char*& to_mid) const { return do_unshift(st, to, to_end, to_mid); }
    int length(_Mbstatet& st, const char* s, const char* end, size_t n) const { return do_length(st, s, end, n); }
    static locale::id id;
    explicit codecvt(size_t refs = 0) : codecvt_base(refs) { _Init(_Locinfo()); }
    codecvt(const _Locinfo& l, size_t refs = 0) : codecvt_base(refs) { _Init(l); }
    codecvt(const _Locinfo&, unsigned long most, _Codecvt_mode mode, size_t refs = 0) : codecvt_base(refs) { _How.set(most, mode); }
    static size_t _Getcat(const locale::facet** out = nullptr, const locale* = nullptr) { if (out && !*out) *out = new codecvt; return _X_CTYPE; }

protected:
    void _Init(const _Locinfo&) { _How.set(kLastLetter, 0); }
    ~codecvt() noexcept override {}
    bool do_always_noconv() const noexcept override { return false; }
    int do_max_length() const noexcept override { return 4; }
    int do_encoding() const noexcept override { return 0; }
    virtual int do_in(_Mbstatet& st, const char* s, const char* end, const char*& mid, C* to, C* to_end, C*& to_mid) const;
    virtual int do_out(_Mbstatet& st, const C* s, const C* end, const C*& mid, char* to, char* to_end, char*& to_mid) const;
    virtual int do_unshift(_Mbstatet&, char* to, char*, char*& to_mid) const { return to_mid = to, ok; }
    virtual int do_length(_Mbstatet&, const char* s, const char* end, size_t n) const;

private:
    _Codecvt_how<C> _How;
};
template <class C, class B, class S> locale::id codecvt<C, B, S>::id;
static_check(sizeof(codecvt<wchar_t, char, _Mbstatet>) == 64 && sizeof(codecvt<char16_t, char, _Mbstatet>) == 24);

// ---- letters and places in a stream
template <class C> struct char_traits;
template <> struct char_traits<char> {
    using int_type = int;
    static int eof() { return -1; }
    static int to_int(char c) { return static_cast<unsigned char>(c); }
};
template <> struct char_traits<wchar_t> {
    using int_type = unsigned short;
    static unsigned short eof() { return 0xffff; }
    static unsigned short to_int(wchar_t c) { return c; }
};
template <class S> class fpos {
public:
    fpos(int64_t offset = 0) : _Myoff(offset), _Fpos(0), _Mystate() {}
    operator int64_t() const { return _Myoff + _Fpos; }

private:
    int64_t _Myoff, _Fpos;
    S _Mystate;
};
using place = fpos<_Mbstatet>;
static_check(sizeof(place) == 24);

template <class C, class T = char_traits<C>> class basic_streambuf {
public:
    using int_type = typename T::int_type;

protected:
    basic_streambuf() : _Plocale(new locale) { _Init(); }
    explicit basic_streambuf(_Uninitialized) {}
    basic_streambuf(const basic_streambuf& o) : _Plocale(new locale(o.getloc())) { _Init(), setp(o.pbase(), o.pptr(), o.epptr()), setg(o.eback(), o.gptr(), o.egptr()); }
    basic_streambuf& operator=(const basic_streambuf& o) {
        if (this != &o) setp(o.pbase(), o.pptr(), o.epptr()), setg(o.eback(), o.gptr(), o.egptr()), pubimbue(o.getloc());
        return *this;
    }

public:
    virtual ~basic_streambuf() noexcept { delete _Plocale; }
    virtual void _Lock() {}
    virtual void _Unlock() {}
    place pubseekoff(int64_t off, int way, int which = 3) { return seekoff(off, way, which); }
    place pubseekoff(int64_t off, unsigned way, unsigned which) { return seekoff(off, static_cast<int>(way), static_cast<int>(which)); }
    place pubseekpos(place at, int which = 3) { return seekpos(at, which); }
    place pubseekpos(place at, unsigned which) { return seekpos(at, static_cast<int>(which)); }
    basic_streambuf* pubsetbuf(C* s, int64_t n) { return setbuf(s, n); }
    locale pubimbue(const locale& l) { locale was = *_Plocale; imbue(l), *_Plocale = l; return was; }
    locale getloc() const { return *_Plocale; }
    int64_t in_avail() { const int64_t n = _Gnavail(); return n > 0 ? n : showmanyc(); }
    int pubsync() { return sync(); }
    int_type sbumpc() { return _Gnavail() > 0 ? T::to_int(*_Gninc()) : uflow(); }
    int_type sgetc() { return _Gnavail() > 0 ? T::to_int(*gptr()) : underflow(); }
    int64_t sgetn(C* s, int64_t n) { return xsgetn(s, n); }
    int_type snextc() { return _Gnavail() > 1 ? T::to_int(*_Gnpreinc()) : sbumpc() == T::eof() ? T::eof() : sgetc(); }
    int_type sputbackc(C c) { return gptr() && eback() < gptr() && c == gptr()[-1] ? T::to_int(*_Gndec()) : pbackfail(T::to_int(c)); }
    void stossc() { if (_Gnavail() > 0) _Gninc(); else uflow(); }
    int_type sungetc() { return gptr() && eback() < gptr() ? T::to_int(*_Gndec()) : pbackfail(T::eof()); }
    int_type sputc(C c) { return _Pnavail() > 0 ? T::to_int(*_Pninc() = c) : overflow(T::to_int(c)); }
    int64_t sputn(const C* s, int64_t n) { return xsputn(s, n); }

protected:
    void swap(basic_streambuf& o) {
        if (this == &o) return;
        C *const gfirst = eback(), *const gnext = gptr(), *const gend = egptr(), *const pfirst = pbase(), *const pnext = pptr(), *const pend = epptr();
        setg(o.eback(), o.gptr(), o.egptr()), setp(o.pbase(), o.pptr(), o.epptr());
        o.setg(gfirst, gnext, gend), o.setp(pfirst, pnext, pend);
        exchange(_Plocale, o._Plocale);
    }
    virtual int_type overflow(int_type = T::eof()) { return T::eof(); }
    virtual int_type pbackfail(int_type = T::eof()) { return T::eof(); }
    virtual int64_t showmanyc() { return 0; }
    virtual int_type underflow() { return T::eof(); }
    virtual int_type uflow() { return underflow() == T::eof() ? T::eof() : T::to_int(*_Gninc()); }
    virtual int64_t xsgetn(C* s, int64_t n) {
        const int64_t wanted = n;
        while (n > 0) {
            if (int64_t here = _Gnavail(); here > 0) {
                here = smaller(here, n);
                memcpy(s, gptr(), static_cast<size_t>(here) * sizeof(C)), gbump(static_cast<int>(here));
                s += here, n -= here;
                continue;
            }
            const int_type c = uflow();
            if (c == T::eof()) break;
            *s++ = static_cast<C>(c), n--;
        }
        return wanted - n;
    }
    virtual int64_t xsputn(const C* s, int64_t n) {
        const int64_t wanted = n;
        while (n > 0) {
            if (int64_t room = _Pnavail(); room > 0) {
                room = smaller(room, n);
                memcpy(pptr(), s, static_cast<size_t>(room) * sizeof(C)), pbump(static_cast<int>(room));
                s += room, n -= room;
                continue;
            }
            if (overflow(T::to_int(*s)) == T::eof()) break;
            s++, n--;
        }
        return wanted - n;
    }
    virtual place seekoff(int64_t, int, int = 3) { return -1; }
    virtual place seekpos(place, int = 3) { return -1; }
    virtual basic_streambuf* setbuf(C*, int64_t) { return this; }
    virtual int sync() { return 0; }
    virtual void imbue(const locale&) {}

    C* eback() const { return *_IGfirst; }
    C* gptr() const { return *_IGnext; }
    C* pbase() const { return *_IPfirst; }
    C* pptr() const { return *_IPnext; }
    C* egptr() const { return *_IGnext + *_IGcount; }
    C* epptr() const { return *_IPnext + *_IPcount; }
    void gbump(int by) { *_IGcount -= by, *_IGnext += by; }
    void setg(C* first, C* next, C* end) { *_IGfirst = first, *_IGnext = next, *_IGcount = static_cast<int>(end - next); }
    void pbump(int by) { *_IPcount -= by, *_IPnext += by; }
    void setp(C* first, C* end) { setp(first, first, end); }
    void setp(C* first, C* next, C* end) { *_IPfirst = first, *_IPnext = next, *_IPcount = static_cast<int>(end - next); }
    C* _Gndec() { return ++*_IGcount, --*_IGnext; }
    C* _Gninc() { return --*_IGcount, (*_IGnext)++; }
    C* _Gnpreinc() { return --*_IGcount, ++*_IGnext; }
    int64_t _Gnavail() const { return *_IGnext ? *_IGcount : 0; }
    void _Init() { _IGfirst = &_Gfirst, _IPfirst = &_Pfirst, _IGnext = &_Gnext, _IPnext = &_Pnext, _IGcount = &_Gcount, _IPcount = &_Pcount, setp(nullptr, nullptr), setg(nullptr, nullptr, nullptr); }
    void _Init(C** gfirst, C** gnext, int* gcount, C** pfirst, C** pnext, int* pcount) { _IGfirst = gfirst, _IPfirst = pfirst, _IGnext = gnext, _IPnext = pnext, _IGcount = gcount, _IPcount = pcount; }
    C* _Pninc() { return --*_IPcount, (*_IPnext)++; }
    int64_t _Pnavail() const { return *_IPnext ? *_IPcount : 0; }

private:
    C *_Gfirst, *_Pfirst, **_IGfirst, **_IPfirst, *_Gnext, *_Pnext, **_IGnext, **_IPnext;
    int _Gcount, _Pcount, *_IGcount, *_IPcount;
    locale* _Plocale;
};
static_check(sizeof(basic_streambuf<char>) == 104);

template <class C, class T = char_traits<C>> class istreambuf_iterator {
public:
    istreambuf_iterator(basic_streambuf<C, T>* from = nullptr) : _Strbuf(from), _Got(!from), _Val(0) {}
    C operator*() const { if (!_Got) peek(); return _Val; }
    istreambuf_iterator& operator++() { if (!_Strbuf || _Strbuf->sbumpc() == T::eof()) _Strbuf = nullptr, _Got = true; else _Got = false; return *this; }
    bool equal(const istreambuf_iterator& o) const { if (!_Got) peek(); if (!o._Got) o.peek(); return !_Strbuf == !o._Strbuf; }

private:
    void peek() const {
        const typename T::int_type c = _Strbuf ? _Strbuf->sgetc() : T::eof();
        if (c == T::eof()) const_cast<istreambuf_iterator*>(this)->_Strbuf = nullptr;
        else _Val = static_cast<C>(c);
        _Got = true;
    }
    basic_streambuf<C, T>* _Strbuf;
    mutable bool _Got;
    mutable C _Val;
};
template <class C, class T = char_traits<C>> class ostreambuf_iterator {
public:
    ostreambuf_iterator(basic_streambuf<C, T>* to) : _Failed(false), _Strbuf(to) {}
    void put(C c) { if (!_Strbuf || _Strbuf->sputc(c) == T::eof()) _Failed = true; }
    bool failed() const { return _Failed; }

private:
    bool _Failed;
    basic_streambuf<C, T>* _Strbuf;
};
static_check(sizeof(istreambuf_iterator<char>) == 16 && sizeof(ostreambuf_iterator<char>) == 16);

// ---- the state of a stream
template <class> class _Iosb {
public:
    enum {
        skipws = 1, unitbuf = 2, uppercase = 4, showbase = 8, showpoint = 0x10, showpos = 0x20, left = 0x40, right = 0x80, internal = 0x100, dec = 0x200, oct = 0x400, hex = 0x800, scientific = 0x1000, fixed = 0x2000, boolalpha = 0x4000,
        adjustfield = 0x1c0, basefield = 0xe00, floatfield = 0x3000, _Fmtmask = 0xffff,
        goodbit = 0, eofbit = 1, failbit = 2, badbit = 4, _Statmask = 0x17, in = 1, out = 2, ate = 4, app = 8, trunc = 0x10, binary = 0x20, _Nocreate = 0x40, _Noreplace = 0x80, beg = 0, cur = 1, end = 2
    };
};
class API ios_base : public _Iosb<int> {
public:
    enum event { erase_event, imbue_event, copyfmt_event };
    using event_callback = void (*)(event, ios_base&, int);
    class failure : public system_error {
    public:
        explicit failure(const char* what) : system_error(stream_error(), what) {}
    };
    class API Init { // the header of iostream has one in every file: the streams are made when this library starts
    public:
        Init() {}
        ~Init() {}
        Init& operator=(const Init&) { return *this; }

    private:
        static void _Init_ctor(Init*) {}
        static void _Init_dtor(Init*) {}
        static int& _Init_cnt_func() { return _Init_cnt; }
        static int _Init_cnt;
    };
    ios_base(const ios_base&) = delete;
    ios_base& operator=(const ios_base&) = delete;
    explicit operator bool() const { return !fail(); }
    bool operator!() const { return fail(); }
    void clear(int state, bool again);
    void clear(int state = goodbit) { clear(state, false); }
    void clear(unsigned state) { clear(static_cast<int>(state)); }
    int rdstate() const { return _Mystate; }
    void setstate(int more, bool again) { if (more) clear(_Mystate | more, again); }
    void setstate(int more) { if (more) clear(_Mystate | more, false); }
    void setstate(unsigned more) { setstate(static_cast<int>(more)); }
    bool good() const { return _Mystate == goodbit; }
    bool eof() const { return _Mystate & eofbit; }
    bool fail() const { return _Mystate & (badbit | failbit); }
    bool bad() const { return _Mystate & badbit; }
    int exceptions() const { return _Except; }
    void exceptions(int which) { _Except = which & _Statmask, clear(_Mystate); }
    void exceptions(unsigned which) { exceptions(static_cast<int>(which)); }
    int flags() const { return _Fmtfl; }
    int flags(int f) { const int was = _Fmtfl; return _Fmtfl = f & _Fmtmask, was; }
    int setf(int f) { return flags(_Fmtfl | (f & _Fmtmask)); }
    int setf(int f, int mask) { return flags((_Fmtfl & ~mask) | (f & mask & _Fmtmask)); }
    void unsetf(int mask) { _Fmtfl &= ~mask; }
    int64_t precision() const { return _Prec; }
    int64_t precision(int64_t n) { const int64_t was = _Prec; return _Prec = n, was; }
    int64_t width() const { return _Wide; }
    int64_t width(int64_t n) { const int64_t was = _Wide; return _Wide = n, was; }
    locale getloc() const { return *_Ploc; }
    locale imbue(const locale&);
    static int xalloc() { return _Index++; }
    long& iword(int i) { return _Findarr(i)._Lo; }
    void*& pword(int i) { return _Findarr(i)._Vp; }
    void register_callback(event_callback, int);
    ios_base& copyfmt(const ios_base&);
    virtual ~ios_base() noexcept { _Ios_base_dtor(this); }
    static bool sync_with_stdio(bool on = true) { const bool was = _Sync; return _Sync = on, was; }
    void swap(ios_base&);
    static void _Addstd(ios_base* s) { s->_Stdstr = 1; }
    size_t _Stdstr;

protected:
    ios_base() {}
    void _Init();

private:
    struct _Iosarray { _Iosarray* _Next; int _Index; long _Lo; void* _Vp; };
    struct _Fnarray { _Fnarray* _Next; int _Index; event_callback _Pfn; };
    void _Callfns(event e) { for (_Fnarray* f = _Calls; f; f = f->_Next) f->_Pfn(e, *this, f->_Index); }
    _Iosarray& _Findarr(int);
    void _Tidy();
    static void _Ios_base_dtor(ios_base*);
    int _Mystate, _Except, _Fmtfl;
    int64_t _Prec, _Wide;
    _Iosarray* _Arr;
    _Fnarray* _Calls;
    locale* _Ploc;
    static int _Index;
    static bool _Sync;
};
static_check(sizeof(ios_base) == 72);

template <class C, class T> class basic_ostream;
template <class C, class T = char_traits<C>> class basic_ios : public ios_base {
public:
    explicit basic_ios(basic_streambuf<C, T>* b) { init(b); }
    virtual ~basic_ios() noexcept {}
    void clear(int state = goodbit, bool again = false) { ios_base::clear(_Mystrbuf ? state : state | badbit, again); }
    void clear(unsigned state) { clear(static_cast<int>(state)); }
    void setstate(int more, bool again = false) { if (more) clear(rdstate() | more, again); }
    void setstate(unsigned more) { setstate(static_cast<int>(more)); }
    basic_ios& copyfmt(const basic_ios& o) {
        if (this != &o) _Tiestr = o._Tiestr, _Fillch = o._Fillch, ios_base::copyfmt(o);
        return *this;
    }
    basic_ostream<C, T>* tie() const { return _Tiestr; }
    basic_ostream<C, T>* tie(basic_ostream<C, T>* to) { basic_ostream<C, T>* const was = _Tiestr; return _Tiestr = to, was; }
    basic_streambuf<C, T>* rdbuf() const { return _Mystrbuf; }
    basic_streambuf<C, T>* rdbuf(basic_streambuf<C, T>* b) { basic_streambuf<C, T>* const was = _Mystrbuf; return _Mystrbuf = b, clear(), was; }
    locale imbue(const locale& l) { locale was = ios_base::imbue(l); if (rdbuf()) rdbuf()->pubimbue(l); return was; }
    C fill() const { return _Fillch; }
    C fill(C c) { const C was = _Fillch; return _Fillch = c, was; }
    char narrow(C c, char other = 0) const { return use_facet<ctype<C>>(getloc()).narrow(c, other); }
    C widen(char c) const { return use_facet<ctype<C>>(getloc()).widen(c); }
    void move(basic_ios&& o) { move(o); }
    void move(basic_ios& o) { if (this != &o) _Mystrbuf = nullptr, _Tiestr = nullptr, swap(o); }
    void swap(basic_ios& o) {
        ios_base::swap(o);
        exchange(_Fillch, o._Fillch), exchange(_Tiestr, o._Tiestr);
    }
    void set_rdbuf(basic_streambuf<C, T>* b) { _Mystrbuf = b; }

protected:
    void init(basic_streambuf<C, T>* b = nullptr, bool standard = false) {
        _Init();
        _Mystrbuf = b, _Tiestr = nullptr, _Fillch = widen(' ');
        if (!b) setstate(badbit);
        if (standard) _Addstd(this);
    }
    basic_ios() {}

private:
    basic_streambuf<C, T>* _Mystrbuf;
    basic_ostream<C, T>* _Tiestr;
    C _Fillch;
};
static_check(sizeof(basic_ios<char>) == 96);

// ---- numbers and time as text
template <class C> class numpunct : public locale::facet { // a mod may put its own in a locale: only the order of the virtual functions counts
public:
    static API locale::id id;
    explicit numpunct(size_t refs = 0) : facet(refs), _Grouping(""), _Dp('.'), _Kseparator(','), _Falsename(nullptr), _Truename(nullptr) {}
    C decimal_point() const { return do_decimal_point(); }
    C thousands_sep() const { return do_thousands_sep(); }
    text grouping() const { return do_grouping(); }
    basic_text<C> name_of(bool v) const { return v ? do_truename() : do_falsename(); }
    static size_t _Getcat(const locale::facet** out = nullptr, const locale* = nullptr) { if (out && !*out) *out = new numpunct; return _X_NUMERIC; }

protected:
    ~numpunct() noexcept override {}
    virtual C do_decimal_point() const { return _Dp; }
    virtual C do_thousands_sep() const { return _Kseparator; }
    virtual text do_grouping() const { return text("", 0); }
    virtual basic_text<C> do_falsename() const { static const C name[] = {'f', 'a', 'l', 's', 'e', 0}; return basic_text<C>(name, 5); }
    virtual basic_text<C> do_truename() const { static const C name[] = {'t', 'r', 'u', 'e', 0}; return basic_text<C>(name, 4); }

private:
    const char* _Grouping;
    C _Dp, _Kseparator;
    const C *_Falsename, *_Truename;
};
template <class C> class collate { public: static API locale::id id; }; // the rest of it is in the mods

template <class C, class I = ostreambuf_iterator<C, char_traits<C>>> class num_put : public locale::facet {
public:
    static locale::id id;
    static size_t _Getcat(const locale::facet** out = nullptr, const locale* = nullptr) { if (out && !*out) *out = new num_put; return _X_NUMERIC; }

protected:
    void _Init(const _Locinfo&) {}
    ~num_put() noexcept override {}

public:
    explicit num_put(size_t refs = 0) : facet(refs) {}
    num_put(const _Locinfo&, size_t refs = 0) : facet(refs) {}
#define EACH_OUT(X) X(bool) X(long) X(unsigned long) X(long long) X(unsigned long long) X(double) X(long double) X(const void*)
#define PUT(V) I put(I to, ios_base& s, C fill, V v) const { return do_put(to, s, fill, v); }
    EACH_OUT(PUT)
#undef PUT

protected:
#define PUT(V) virtual I do_put(I, ios_base&, C fill, V) const;
    EACH_OUT(PUT)
#undef PUT

private: // what the headers call from the functions a compiler may put into the mod
    I _Fput(I, ios_base&, C fill, const char* s, size_t n) const;
    I _Iput(I, ios_base&, C fill, char* s, size_t n) const;
    I _Put(I to, const C* s, size_t n) const { for (; n; n--, s++) to.put(*s); return to; }
    I _Rep(I to, C c, size_t n) const { for (; n; n--) to.put(c); return to; }
    char* _Ifmt(char* f, const char* kind, int flags) const;
    char* _Ffmt(char* f, char size, int flags) const;
};
template <class C, class I = istreambuf_iterator<C, char_traits<C>>> class num_get : public locale::facet {
public:
    static locale::id id;

protected:
    ~num_get() noexcept override {}
    void _Init(const _Locinfo&) {}

public:
    static size_t _Getcat(const locale::facet** out = nullptr, const locale* = nullptr) { if (out && !*out) *out = new num_get; return _X_NUMERIC; }
    num_get(const _Locinfo&, size_t refs = 0) : facet(refs) {}
    explicit num_get(size_t refs = 0) : facet(refs) {}
#define EACH_IN(X) X(bool&) X(unsigned short&) X(unsigned int&) X(long&) X(unsigned long&) X(long long&) X(unsigned long long&) X(float&) X(double&) X(long double&) X(void*&)
#define GET(V) I get(I from, I end, ios_base& s, int& state, V v) const { return do_get(from, end, s, state, v); }
    EACH_IN(GET)
#undef GET

protected:
#define GET(V) virtual I do_get(I, I, ios_base&, int& state, V) const;
    EACH_IN(GET)
#undef GET

private:
    int _Getifld(char* s, I& from, I& end, int base_flags, const locale&) const;
    int _Getffld(char* s, I& from, I& end, ios_base&, int* exponent) const;
    int _Getffldx(char* s, I& from, I& end, ios_base&, int* exponent) const;
};
template <class C, class I = ostreambuf_iterator<C, char_traits<C>>> class time_put : public locale::facet {
public:
    I put(I to, ios_base& s, C fill, const tm* t, const C* f, const C* end) const;
    I put(I to, ios_base& s, C fill, const tm* t, char what, char how = 0) const { return do_put(to, s, fill, t, what, how); }
    static locale::id id;
    static size_t _Getcat(const locale::facet** out = nullptr, const locale* = nullptr) { if (out && !*out) *out = new time_put; return _X_TIME; }
    explicit time_put(size_t refs = 0) : facet(refs) {}
    time_put(const _Locinfo&, size_t refs = 0) : facet(refs) {}

protected:
    time_put(const char*, size_t refs = 0) : facet(refs) {}
    void _Init(const _Locinfo&) {}
    ~time_put() noexcept override {}
    virtual I do_put(I to, ios_base&, C fill, const tm*, char what, char how = 0) const;

private:
    _Timevec _Tnames;
};

class API time_base : public locale::facet {
public:
    enum dateorder { no_order, dmy, mdy, ymd, ydm };
    explicit time_base(size_t refs = 0) : facet(refs) {}
    ~time_base() noexcept override {}
};
template <class C, class I = istreambuf_iterator<C, char_traits<C>>> class time_get : public time_base {
public:
    static locale::id id;
    dateorder date_order() const { return do_date_order(); }
    I get_time(I from, I end, ios_base& s, int& state, tm* t) const { return do_get_time(from, end, s, state, t); }
    I get_date(I from, I end, ios_base& s, int& state, tm* t) const { return do_get_date(from, end, s, state, t); }
    I get_weekday(I from, I end, ios_base& s, int& state, tm* t) const { return do_get_weekday(from, end, s, state, t); }
    I get_monthname(I from, I end, ios_base& s, int& state, tm* t) const { return do_get_monthname(from, end, s, state, t); }
    I get_year(I from, I end, ios_base& s, int& state, tm* t) const { return do_get_year(from, end, s, state, t); }
    I get(I from, I end, ios_base& s, int& state, tm* t, const C* f, const C* f_end) const;
    I get(I from, I end, ios_base& s, int& state, tm* t, char what, char how = 0) const { return do_get(from, end, s, state, t, what, how); }
    explicit time_get(size_t refs = 0) : time_base(refs) { _Init(_Locinfo()); }
    time_get(const _Locinfo& l, size_t refs = 0) : time_base(refs) { _Init(l); }
    static size_t _Getcat(const locale::facet** out = nullptr, const locale* = nullptr) { if (out && !*out) *out = new time_get; return _X_TIME; }

protected:
    time_get(const char* name, size_t refs = 0) : time_base(refs) { _Init(_Locinfo(name)); }
    ~time_get() noexcept override {}
    template <class W> API void _Getvals(W, const _Locinfo& l) { _Cvt = l._Getcvt(), _Days = nullptr, _Months = nullptr; }
    void _Init(const _Locinfo& l) { _Getvals(wchar_t(), l), _Dateorder = mdy; }
    virtual dateorder do_date_order() const { return _Dateorder; }
    virtual I do_get_time(I from, I end, ios_base& s, int& state, tm* t) const { return _Getfmt(from, end, s, state, t, "%H : %M : %S"); }
    virtual I do_get_date(I, I, ios_base&, int&, tm*) const;
    virtual I do_get_weekday(I, I, ios_base&, int&, tm*) const;
    virtual I do_get_monthname(I, I, ios_base&, int&, tm*) const;
    virtual I do_get_year(I, I, ios_base&, int&, tm*) const;
    virtual I do_get(I, I, ios_base&, int&, tm*, char what, char how) const;
    I _Getfmt(I, I, ios_base&, int& state, tm*, const char* f) const;

private:
    void _Tidy() {}
    int _Getint(I& from, I& end, int low, int high, int& v, const ctype<C>&) const;
    const C *_Days, *_Months;
    dateorder _Dateorder;
    _Cvtvec _Cvt;
};
template <class C, class I> locale::id time_get<C, I>::id;
template <class C, class I> locale::id num_put<C, I>::id;
template <class C, class I> locale::id num_get<C, I>::id;
template <class C, class I> locale::id time_put<C, I>::id;

// ---- the streams
#pragma vtordisp(push, 2) // as in the headers the mods were compiled with
template <class C, class T = char_traits<C>> class basic_ostream : virtual public basic_ios<C, T> {
public:
    using Ios = basic_ios<C, T>;
    using Buffer = basic_streambuf<C, T>;
    explicit basic_ostream(Buffer* b, bool standard = false) { this->init(b, standard); }
    basic_ostream(_Uninitialized, bool standard = true) { if (standard) Ios::_Addstd(this); }
    virtual ~basic_ostream() noexcept {}
    basic_ostream(const basic_ostream&) = delete;
    basic_ostream& operator=(const basic_ostream&) = delete;

    class sentry { // around every output: what the stream is tied to is written first
    public:
        explicit sentry(basic_ostream& s) : _Myostr(s) {
            if (s.rdbuf()) s.rdbuf()->_Lock();
            if (s.good() && s.tie() && s.tie() != &s) s.tie()->flush();
            _Ok = s.good();
        }
        ~sentry() noexcept {
            _Myostr._Osfx();
            if (_Myostr.rdbuf()) _Myostr.rdbuf()->_Unlock();
        }
        explicit operator bool() const { return _Ok; }

    private:
        basic_ostream& _Myostr;
        bool _Ok;
    };
    bool opfx() { if (this->good() && this->tie() && this->tie() != this) this->tie()->flush(); return this->good(); }
    void osfx() { _Osfx(); }
    void _Osfx() {
        try {
            if (this->good() && this->flags() & ios_base::unitbuf && this->rdbuf()->pubsync() == -1) this->setstate(ios_base::badbit);
        } catch (...) {}
    }
    basic_ostream& operator<<(basic_ostream& (*f)(basic_ostream&)) { return f(*this); }
    basic_ostream& operator<<(Ios& (*f)(Ios&)) { return f(*this), *this; }
    basic_ostream& operator<<(ios_base& (*f)(ios_base&)) { return f(*this), *this; }
    basic_ostream& operator<<(bool v) { return _Number(v); }
    basic_ostream& operator<<(short v) { return _Plain() ? _Number(static_cast<long>(v)) : _Number(static_cast<long>(static_cast<unsigned short>(v))); }
    basic_ostream& operator<<(unsigned short v) { return _Number(static_cast<unsigned long>(v)); }
    basic_ostream& operator<<(int v) { return _Number(static_cast<long>(v)); }
    basic_ostream& operator<<(unsigned v) { return _Number(static_cast<unsigned long>(v)); }
    basic_ostream& operator<<(long v) { return _Number(v); }
    basic_ostream& operator<<(unsigned long v) { return _Number(v); }
    basic_ostream& operator<<(long long v) { return _Number(v); }
    basic_ostream& operator<<(unsigned long long v) { return _Number(v); }
    basic_ostream& operator<<(float v) { return _Number(static_cast<double>(v)); }
    basic_ostream& operator<<(double v) { return _Number(v); }
    basic_ostream& operator<<(long double v) { return _Number(v); }
    basic_ostream& operator<<(const void* v) { return _Number(v); }
    basic_ostream& operator<<(Buffer* from);
    basic_ostream& put(C c) { return _Do([&](Buffer* b) { return b->sputc(c) != T::eof(); }); }
    basic_ostream& write(const C* s, int64_t n) { return _Do([&](Buffer* b) { return b->sputn(s, n) == n; }); }
    basic_ostream& flush() { return this->rdbuf() ? _Do([](Buffer* b) { return b->pubsync() != -1; }) : *this; }
    basic_ostream& seekp(place at) {
        const sentry ok(*this);
        if (!this->fail() && static_cast<int64_t>(this->rdbuf()->pubseekpos(at, ios_base::out)) == -1) this->setstate(ios_base::failbit);
        return *this;
    }
    basic_ostream& seekp(int64_t off, int way) {
        const sentry ok(*this);
        if (!this->fail() && static_cast<int64_t>(this->rdbuf()->pubseekoff(off, way, ios_base::out)) == -1) this->setstate(ios_base::failbit);
        return *this;
    }
    place tellp() { const sentry ok(*this); return this->fail() ? place(-1) : this->rdbuf()->pubseekoff(0, ios_base::cur, ios_base::out); }

protected:
    basic_ostream(basic_ostream&& o) { this->init(), this->move(static_cast<Ios&&>(o)); }
    basic_ostream& operator=(basic_ostream&& o) { return swap(o), *this; }
    void swap(basic_ostream& o) { if (this != &o) Ios::swap(o); }

private:
    bool _Plain() const { const int base = this->flags() & ios_base::basefield; return base != ios_base::oct && base != ios_base::hex; }
    template <class F> basic_ostream& _Do(F work) {
        int state = ios_base::goodbit;
        const sentry ok(*this);
        if (!ok) state = ios_base::badbit;
        else try { if (!work(this->rdbuf())) state = ios_base::badbit; } catch (...) { this->setstate(ios_base::badbit, true); }
        return this->setstate(state), *this;
    }
    template <class V> basic_ostream& _Number(V v) {
        int state = ios_base::goodbit;
        const sentry ok(*this);
        if (ok) try {
            if (use_facet<num_put<C>>(this->getloc()).put(ostreambuf_iterator<C, T>(this->rdbuf()), *this, this->fill(), v).failed()) state = ios_base::badbit;
        } catch (...) { this->setstate(ios_base::badbit, true); }
        return this->setstate(state), *this;
    }
};
static_check(sizeof(basic_ostream<char>) == 112);

template <class C, class T = char_traits<C>> class basic_istream : virtual public basic_ios<C, T> {
public:
    using Ios = basic_ios<C, T>;
    using Buffer = basic_streambuf<C, T>;
    using int_type = typename T::int_type;
    explicit basic_istream(Buffer* b, bool standard = false) : _Chcount(0) { this->init(b, standard); }
    basic_istream(Buffer* b, bool standard, bool plain) : _Chcount(0) { if (!plain) this->init(b, standard); }
    explicit basic_istream(_Uninitialized) : _Chcount(0) { Ios::_Addstd(this); }
    virtual ~basic_istream() noexcept {}
    basic_istream(const basic_istream&) = delete;
    basic_istream& operator=(const basic_istream&) = delete;

    class sentry {
    public:
        explicit sentry(basic_istream& s, bool keep_spaces = false) : _Myistr(s) {
            if (s.rdbuf()) s.rdbuf()->_Lock();
            _Ok = s._Ipfx(keep_spaces);
        }
        ~sentry() noexcept { if (_Myistr.rdbuf()) _Myistr.rdbuf()->_Unlock(); }
        explicit operator bool() const { return _Ok; }

    private:
        basic_istream& _Myistr;
        bool _Ok;
    };
    bool _Ipfx(bool keep_spaces = false);
    bool ipfx(bool keep_spaces = false) { return _Ipfx(keep_spaces); }
    void isfx() {}
    basic_istream& operator>>(basic_istream& (*f)(basic_istream&)) { return f(*this); }
    basic_istream& operator>>(Ios& (*f)(Ios&)) { return f(*this), *this; }
    basic_istream& operator>>(ios_base& (*f)(ios_base&)) { return f(*this), *this; }
    basic_istream& operator>>(bool& v) { return _Number(v); }
    basic_istream& operator>>(short& v) { return _Narrow(v, 0x7fff); }
    basic_istream& operator>>(unsigned short& v) { return _Number(v); }
    basic_istream& operator>>(int& v) { return _Narrow(v, INT32_MAX); }
    basic_istream& operator>>(unsigned& v) { return _Number(v); }
    basic_istream& operator>>(long& v) { return _Number(v); }
    basic_istream& operator>>(unsigned long& v) { return _Number(v); }
    basic_istream& operator>>(long long& v) { return _Number(v); }
    basic_istream& operator>>(unsigned long long& v) { return _Number(v); }
    basic_istream& operator>>(float& v) { return _Number(v); }
    basic_istream& operator>>(double& v) { return _Number(v); }
    basic_istream& operator>>(long double& v) { return _Number(v); }
    basic_istream& operator>>(void*& v) { return _Number(v); }
    basic_istream& operator>>(Buffer* to) { return _Copy(*to, false, 0); }
    int_type get();
    basic_istream& get(C& out) { const int_type c = get(); if (c != T::eof()) out = static_cast<C>(c); return *this; }
    basic_istream& get(C* s, int64_t room) { return get(s, room, this->widen('\n')); }
    basic_istream& get(C* s, int64_t room, C stop) { return _Line(s, room, stop, false); }
    basic_istream& get(Buffer& to) { return get(to, this->widen('\n')); }
    basic_istream& get(Buffer& to, C stop) { return _Copy(to, true, stop); }
    basic_istream& getline(C* s, int64_t room) { return getline(s, room, this->widen('\n')); }
    basic_istream& getline(C* s, int64_t room, C stop) { return _Line(s, room, stop, true); }
    basic_istream& ignore(int64_t n = 1, int_type stop = T::eof());
    basic_istream& read(C* s, int64_t n);
    int64_t readsome(C* s, int64_t n);
    int_type peek();
    basic_istream& putback(C c) { return _Back([&](Buffer* b) { return b->sputbackc(c); }); }
    basic_istream& unget() { return _Back([](Buffer* b) { return b->sungetc(); }); }
    int64_t gcount() const { return _Chcount; }
    int sync();
    basic_istream& seekg(place at) { return _Seek([&](Buffer* b) { return b->pubseekpos(at, ios_base::in); }); }
    basic_istream& seekg(int64_t off, int way) { return _Seek([&](Buffer* b) { return b->pubseekoff(off, way, ios_base::in); }); }
    place tellg() { const sentry ok(*this, true); return this->fail() ? place(-1) : this->rdbuf()->pubseekoff(0, ios_base::cur, ios_base::in); }

protected:
    basic_istream(basic_istream&& o) : _Chcount(o._Chcount) { this->init(), this->move(static_cast<Ios&&>(o)), o._Chcount = 0; }
    basic_istream& operator=(basic_istream&& o) { return swap(o), *this; }
    void swap(basic_istream& o) { if (this != &o) Ios::swap(o), exchange(_Chcount, o._Chcount); }

private:
    template <class V> basic_istream& _Number(V& v) {
        int state = ios_base::goodbit;
        const sentry ok(*this);
        if (ok) try {
            const istreambuf_iterator<C, T> from(this->rdbuf()), end;
            use_facet<num_get<C>>(this->getloc()).get(from, end, *this, state, v);
        } catch (...) { this->setstate(ios_base::badbit, true); }
        return this->setstate(state), *this;
    }
    template <class V> basic_istream& _Narrow(V& v, long most) { // read as a long, then cut to what fits
        long all = 0;
        const bool was_fine = !this->fail();
        _Number(all);
        if (!was_fine && this->fail()) return *this;
        const bool over = all > most || all < -most - 1;
        v = static_cast<V>(all > most ? most : all < -most - 1 ? -most - 1 : all);
        if (over) this->setstate(ios_base::failbit);
        return *this;
    }
    basic_istream& _Line(C*, int64_t room, C stop, bool takes_stop);
    basic_istream& _Copy(Buffer& to, bool stops, C stop);
    template <class F> basic_istream& _Back(F work) {
        _Chcount = 0;
        this->clear(this->rdstate() & ~ios_base::eofbit);
        const sentry ok(*this, true);
        if (ok && work(this->rdbuf()) == T::eof()) this->setstate(ios_base::badbit);
        return *this;
    }
    template <class F> basic_istream& _Seek(F work) {
        this->clear(this->rdstate() & ~ios_base::eofbit);
        const sentry ok(*this, true);
        if (!this->fail() && static_cast<int64_t>(work(this->rdbuf())) == -1) this->setstate(ios_base::failbit);
        return *this;
    }
    int64_t _Chcount;
};
static_check(sizeof(basic_istream<char>) == 120);

template <class C, class T = char_traits<C>> class basic_iostream : public basic_istream<C, T>, public basic_ostream<C, T> {
public:
    explicit basic_iostream(basic_streambuf<C, T>* b) : basic_istream<C, T>(b, false), basic_ostream<C, T>(_Noinit, false) {}
    virtual ~basic_iostream() noexcept {}

protected:
    basic_iostream(basic_iostream&& o) : basic_istream<C, T>(o.rdbuf(), false, false), basic_ostream<C, T>(_Noinit, false) { this->init(), this->move(static_cast<basic_ios<C, T>&&>(o)); }
    basic_iostream& operator=(basic_iostream&& o) { return swap(o), *this; }
    void swap(basic_iostream& o) { basic_istream<C, T>::swap(o); }
};
static_check(sizeof(basic_iostream<char>) == 128);
#pragma vtordisp(pop)

}
