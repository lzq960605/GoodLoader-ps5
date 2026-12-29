// The streams: their state, input and output, and the ones that speak to the console, which is the log here.
#include "std.h"

namespace std {

int ios_base::Init::_Init_cnt = 1;
int ios_base::_Index;
bool ios_base::_Sync = true;

void ios_base::clear(int state, bool again) {
    _Mystate = state &= _Statmask;
    const int asked = state & _Except;
    if (!asked) return;
    if (again) throw;
    throw failure(asked & badbit ? "ios_base::badbit set" : asked & failbit ? "ios_base::failbit set" : "ios_base::eofbit set");
}
void ios_base::_Init() {
    _Stdstr = 0, _Mystate = goodbit, _Except = goodbit, _Fmtfl = skipws | dec, _Prec = 6, _Wide = 0, _Arr = nullptr, _Calls = nullptr;
    _Ploc = new locale;
}
void ios_base::_Tidy() {
    _Callfns(erase_event);
    for (_Iosarray* next; _Arr; _Arr = next) next = _Arr->_Next, delete _Arr;
    for (_Fnarray* next; _Calls; _Calls = next) next = _Calls->_Next, delete _Calls;
}
void ios_base::_Ios_base_dtor(ios_base* s) {
    if (s->_Stdstr) return; // cout and its like stay
    s->_Tidy();
    delete s->_Ploc;
}
locale ios_base::imbue(const locale& l) {
    locale was = *_Ploc;
    *_Ploc = l, _Callfns(imbue_event);
    return was;
}
void ios_base::register_callback(event_callback f, int i) { _Calls = new _Fnarray{_Calls, i, f}; }
ios_base::_Iosarray& ios_base::_Findarr(int i) {
    static _Iosarray none;
    _Iosarray* spare = nullptr;
    if (i < 0) return setstate(badbit), none = {}, none;
    for (_Iosarray* p = _Arr; p; p = p->_Next) {
        if (p->_Index == i) return *p;
        if (!spare && !p->_Lo && !p->_Vp) spare = p;
    }
    if (!spare) _Arr = spare = new _Iosarray{_Arr, i, 0, nullptr};
    return spare->_Index = i, *spare;
}
ios_base& ios_base::copyfmt(const ios_base& o) {
    if (this == &o) return *this;
    _Tidy();
    *_Ploc = *o._Ploc, _Fmtfl = o._Fmtfl, _Prec = o._Prec, _Wide = o._Wide;
    for (const _Iosarray* p = o._Arr; p; p = p->_Next)
        if (p->_Lo || p->_Vp) iword(p->_Index) = p->_Lo, pword(p->_Index) = p->_Vp;
    for (const _Fnarray* p = o._Calls; p; p = p->_Next) register_callback(p->_Pfn, p->_Index);
    _Callfns(copyfmt_event), exceptions(o._Except);
    return *this;
}
void ios_base::swap(ios_base& o) {
    if (this == &o) return;
    exchange(_Mystate, o._Mystate), exchange(_Except, o._Except), exchange(_Fmtfl, o._Fmtfl), exchange(_Prec, o._Prec), exchange(_Wide, o._Wide);
    exchange(_Arr, o._Arr), exchange(_Calls, o._Calls), exchange(_Ploc, o._Ploc);
}

template <class C, class T> basic_ostream<C, T>& basic_ostream<C, T>::operator<<(Buffer* from) {
    bool any = false;
    int state = ios_base::goodbit;
    const sentry ok(*this);
    if (ok && from) try {
        for (typename T::int_type c = from->sgetc(); c != T::eof(); c = from->snextc(), any = true)
            if (this->rdbuf()->sputc(static_cast<C>(c)) == T::eof()) { state = ios_base::badbit; break; }
    } catch (...) { this->setstate(ios_base::badbit, true); }
    this->width(0);
    return this->setstate(!from ? ios_base::badbit : any ? state : state | ios_base::failbit), *this;
}

template <class C, class T> bool basic_istream<C, T>::_Ipfx(bool keep_spaces) {
    if (!this->good()) return this->setstate(ios_base::failbit), false;
    if (this->tie()) this->tie()->flush();
    if (keep_spaces || !(this->flags() & ios_base::skipws)) return true;
    try {
        const ctype<C>& letters = use_facet<ctype<C>>(this->getloc());
        for (int_type c = this->rdbuf()->sgetc();; c = this->rdbuf()->snextc()) {
            if (c == T::eof()) { this->setstate(ios_base::failbit | ios_base::eofbit); break; }
            if (!letters.is(ctype_base::space, static_cast<C>(c))) break;
        }
    } catch (...) { this->setstate(ios_base::badbit, true); }
    return this->good();
}
template <class C, class T> typename T::int_type basic_istream<C, T>::get() {
    int_type c = T::eof();
    int state = ios_base::goodbit;
    _Chcount = 0;
    const sentry ok(*this, true);
    if (ok) try {
        c = this->rdbuf()->sbumpc();
        if (c == T::eof()) state = ios_base::eofbit | ios_base::failbit;
        else _Chcount = 1;
    } catch (...) { this->setstate(ios_base::badbit, true); }
    return this->setstate(state), c;
}
template <class C, class T> basic_istream<C, T>& basic_istream<C, T>::_Line(C* s, int64_t room, C stop, bool takes_stop) {
    int state = ios_base::goodbit;
    _Chcount = 0;
    const sentry ok(*this, true);
    if (ok && room > 0) try {
        for (int_type c = this->rdbuf()->sgetc();; c = this->rdbuf()->snextc()) {
            if (c == T::eof()) { state |= ios_base::eofbit; break; }
            if (static_cast<C>(c) == stop) {
                if (takes_stop) _Chcount++, this->rdbuf()->sbumpc();
                break;
            }
            if (--room <= 0) { if (takes_stop) state |= ios_base::failbit; break; }
            *s++ = static_cast<C>(c), _Chcount++;
        }
        *s = 0;
    } catch (...) { *s = 0, this->setstate(ios_base::badbit, true); }
    return this->setstate(_Chcount ? state : state | ios_base::failbit), *this;
}
template <class C, class T> basic_istream<C, T>& basic_istream<C, T>::_Copy(Buffer& to, bool stops, C stop) {
    int state = ios_base::goodbit;
    bool any = false;
    if (stops) _Chcount = 0;
    const sentry ok(*this, stops);
    if (ok) try {
        for (int_type c = this->rdbuf()->sgetc();; c = this->rdbuf()->snextc()) {
            if (c == T::eof()) { state |= ios_base::eofbit; break; }
            if ((stops && static_cast<C>(c) == stop) || to.sputc(static_cast<C>(c)) == T::eof()) break;
            any = true, _Chcount += stops;
        }
    } catch (...) { this->setstate(ios_base::badbit, true); }
    return this->setstate(any ? state : state | ios_base::failbit), *this;
}
template <class C, class T> basic_istream<C, T>& basic_istream<C, T>::ignore(int64_t n, int_type stop) {
    constexpr int64_t kEndless = 0x7fffffffffffffff;
    int state = ios_base::goodbit;
    _Chcount = 0;
    const sentry ok(*this, true);
    if (ok) try {
        while (n == kEndless || n-- > 0) {
            const int_type c = this->rdbuf()->sbumpc();
            if (c == T::eof()) { state = ios_base::eofbit; break; }
            _Chcount++;
            if (c == stop) break;
        }
    } catch (...) { this->setstate(ios_base::badbit, true); }
    return this->setstate(state), *this;
}
template <class C, class T> basic_istream<C, T>& basic_istream<C, T>::read(C* s, int64_t n) {
    int state = ios_base::goodbit;
    _Chcount = 0;
    const sentry ok(*this, true);
    if (ok && n > 0) try {
        _Chcount = this->rdbuf()->sgetn(s, n);
        if (_Chcount != n) state = ios_base::eofbit | ios_base::failbit;
    } catch (...) { this->setstate(ios_base::badbit, true); }
    return this->setstate(state), *this;
}
template <class C, class T> int64_t basic_istream<C, T>::readsome(C* s, int64_t n) {
    _Chcount = 0;
    const sentry ok(*this, true);
    if (!ok) return this->setstate(ios_base::failbit), 0;
    const int64_t there = this->rdbuf()->in_avail();
    if (there < 0) this->setstate(ios_base::eofbit);
    else if (there > 0) read(s, smaller(n, there));
    return _Chcount;
}
template <class C, class T> typename T::int_type basic_istream<C, T>::peek() {
    int_type c = T::eof();
    int state = ios_base::goodbit;
    _Chcount = 0;
    const sentry ok(*this, true);
    if (ok) try {
        c = this->rdbuf()->sgetc();
        if (c == T::eof()) state = ios_base::eofbit;
    } catch (...) { this->setstate(ios_base::badbit, true); }
    return this->setstate(state), c;
}
template <class C, class T> int basic_istream<C, T>::sync() {
    const sentry ok(*this, true);
    if (!this->rdbuf()) return -1;
    if (this->rdbuf()->pubsync() == -1) return this->setstate(ios_base::badbit), -1;
    return 0;
}

#define STREAMS(C) \
    template class API basic_streambuf<C>; \
    template class API basic_ios<C>; \
    template class API basic_ostream<C>; \
    template class API basic_istream<C>; \
    template class API basic_iostream<C>;
STREAMS(char) STREAMS(wchar_t)
template class API _Iosb<int>;
extern API const int64_t _BADOFF;
const int64_t _BADOFF = -1;

// ---- the console
static _iobuf* console(unsigned number) { return __acrt_iob_func(number); }
template <class C> class Console : public basic_streambuf<C> {
public:
    explicit Console(unsigned number) : _Number(number) {}

protected:
    using Traits = char_traits<C>;
    typename Traits::int_type overflow(typename Traits::int_type c) override {
        const C one = static_cast<C>(c);
        return c == Traits::eof() || xsputn(&one, 1) == 1 ? c : Traits::eof();
    }
    int64_t xsputn(const C* s, int64_t n) override {
        if constexpr (sizeof(C) == 1) return static_cast<int64_t>(fwrite(s, 1, static_cast<size_t>(n), console(_Number)));
        for (int64_t i = 0; i < n; i++)
            if (fputwc(static_cast<unsigned short>(s[i]), console(_Number)) == 0xffff) return i;
        return n;
    }
    int sync() override { return fflush(console(_Number)); }

private:
    unsigned _Number;
};
// cout and its like, for one kind of letters
#define CONSOLE(C, out, err, log, in) \
    static Console<C> g_##out(1), g_##err(2), g_##in(0); \
    extern API basic_ostream<C> out, err, log; \
    extern API basic_istream<C> in; \
    basic_ostream<C> out(&g_##out, true), err(&g_##err, true), log(&g_##err, true); \
    basic_istream<C> in(&g_##in, true); \
    extern API basic_ostream<C> *_Ptr_##out, *_Ptr_##err, *_Ptr_##log; \
    extern API basic_istream<C>* _Ptr_##in; \
    basic_ostream<C> *_Ptr_##out = &out, *_Ptr_##err = &err, *_Ptr_##log = &log; \
    basic_istream<C>* _Ptr_##in = &in; \
    static const bool g_##out##_tied = (in.tie(&out), err.tie(&out), err.setf(ios_base::unitbuf), true);
CONSOLE(char, cout, cerr, clog, cin)
CONSOLE(wchar_t, wcout, wcerr, wclog, wcin)
class API _Winit { // as ios_base::Init, for the wide ones
public:
    _Winit() {}
    ~_Winit() {}
    _Winit& operator=(const _Winit&) { return *this; }

private:
    static int _Init_cnt;
};
int _Winit::_Init_cnt = 1;
class API _UShinit {
public:
    _UShinit() {}
    ~_UShinit() {}
    _UShinit& operator=(const _UShinit&) { return *this; }

private:
    static int _Init_cnt;
};
int _UShinit::_Init_cnt = 1;
class API _Init_locks {
public:
    _Init_locks() {}
    ~_Init_locks() {}
    _Init_locks& operator=(const _Init_locks&) { return *this; }

private:
    static void _Init_locks_ctor(_Init_locks*) {}
    static void _Init_locks_dtor(_Init_locks*) {}
};

// ---- how std::filebuf opens its file
static _iobuf* open(const wchar_t* name, int mode) {
    enum { kIn = ios_base::in, kOut = ios_base::out, kTrunc = ios_base::trunc, kApp = ios_base::app, kBin = ios_base::binary };
    static const struct { int mode; wchar_t how[4]; } kModes[] = {
        {kIn, L"r"}, {kOut, L"w"}, {kOut | kTrunc, L"w"}, {kOut | kApp, L"a"}, {kIn | kBin, L"rb"}, {kOut | kBin, L"wb"}, {kOut | kTrunc | kBin, L"wb"}, {kOut | kApp | kBin, L"ab"},
        {kIn | kOut, L"r+"}, {kIn | kOut | kTrunc, L"w+"}, {kIn | kOut | kApp, L"a+"}, {kIn | kOut | kBin, L"r+b"}, {kIn | kOut | kTrunc | kBin, L"w+b"}, {kIn | kOut | kApp | kBin, L"a+b"},
    };
    const bool at_end = mode & ios_base::ate, only_new = mode & ios_base::_Noreplace;
    if (mode & ios_base::_Nocreate) mode |= kIn;
    if (mode & kApp) mode |= kOut;
    mode &= ~(ios_base::ate | ios_base::_Nocreate | ios_base::_Noreplace);
    const wchar_t* how = nullptr;
    for (const auto& m : kModes) if (m.mode == mode) how = m.how;
    if (!how) return nullptr;
    if (only_new && mode & (kOut | kApp))
        if (_iobuf* const there = _wfopen(name, L"r")) return fclose(there), nullptr;
    _iobuf* const f = _wfopen(name, how);
    if (!f || !at_end || !fseek(f, 0, 2)) return f;
    return fclose(f), nullptr;
}
API _iobuf* _Fiopen(const wchar_t* name, int mode, int) { return open(name, mode); }
API _iobuf* _Fiopen(const char* name, int mode, int) {
    wchar_t wide[520];
    constexpr unsigned kUtf8 = 65001;
    return MultiByteToWideChar(kUtf8, 0, name, -1, wide, 520) ? open(wide, mode) : nullptr;
}

template <class A> struct _Smanip { void (*_Pfun)(ios_base&, A); A _Manarg; };
API _Smanip<int> setiosflags(int f) { return {[](ios_base& s, int v) { s.setf(v); }, f}; }
API _Smanip<int> resetiosflags(int f) { return {[](ios_base& s, int v) { s.setf(0, v); }, f}; }
API _Smanip<int> setbase(int base) { return {[](ios_base& s, int v) { s.setf(v == 8 ? ios_base::oct : v == 10 ? ios_base::dec : v == 16 ? ios_base::hex : 0, ios_base::basefield); }, base}; }
API _Smanip<long long> setprecision(long long n) { return {[](ios_base& s, long long v) { s.precision(v); }, n}; }
API _Smanip<long long> setw(long long n) { return {[](ios_base& s, long long v) { s.width(v); }, n}; }

}
