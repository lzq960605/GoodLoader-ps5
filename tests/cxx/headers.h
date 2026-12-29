// What Microsoft's headers compile into a mod itself, on top of the classes msvcp140.dll has: string and file streams, a facet of its own, mutex and thread. Written after what
// those headers do, so that our library meets the same calls and the same fields as from a real mod.
#pragma once
#define API __declspec(dllimport)
#include "../../port/cxx/std.h"
extern "C" {
FROM _iobuf* _wfsopen(const wchar_t*, const wchar_t*, int);
FROM int fgetc(_iobuf*);
FROM int ungetc(int, _iobuf*);
FROM size_t fread(void*, size_t, size_t, _iobuf*);
FROM int _fseeki64(_iobuf*, long long, int);
FROM int fgetpos(_iobuf*, long long*);
FROM int fsetpos(_iobuf*, const long long*);
FROM int _get_stream_buffer_pointers(_iobuf*, char***, char***, int**);

}
namespace std {
#define THERE(C) \
    extern template class API basic_streambuf<C>; extern template class API basic_ios<C>; extern template class API basic_ostream<C>; extern template class API basic_istream<C>; extern template class API basic_iostream<C>; \
    extern template class API num_put<C>; extern template class API num_get<C>; extern template class API time_put<C>; extern template class API time_get<C>;
THERE(char) THERE(wchar_t)
API extern basic_ostream<char> cout, cerr;
API extern basic_istream<char> cin;
API extern basic_ostream<wchar_t> wcout;
API _iobuf* _Fiopen(const char*, int, int);
template <class A> struct _Smanip { void (*_Pfun)(ios_base&, A); A _Manarg; };
API _Smanip<long long> setw(long long);
API _Smanip<long long> setprecision(long long);
API _Smanip<int> setbase(int);
template <class C, class A> basic_ostream<C>& operator<<(basic_ostream<C>& s, const _Smanip<A>& m) { return (*m._Pfun)(s, m._Manarg), s; }
template <class C> basic_ostream<C>& operator<<(basic_ostream<C>& s, const C* t) { // as <ostream> puts a text out, with the filling
    size_t n = 0;
    while (t[n]) n++;
    int state = ios_base::goodbit;
    int64_t pad = s.width() <= 0 || s.width() <= static_cast<int64_t>(n) ? 0 : s.width() - static_cast<int64_t>(n);
    const typename basic_ostream<C>::sentry ok(s);
    if (!ok) state |= ios_base::badbit;
    else {
        try {
            if ((s.flags() & ios_base::adjustfield) != ios_base::left) for (; pad > 0; pad--) if (s.rdbuf()->sputc(s.fill()) == char_traits<C>::eof()) { state |= ios_base::badbit; break; }
            if (state == ios_base::goodbit && s.rdbuf()->sputn(t, static_cast<int64_t>(n)) != static_cast<int64_t>(n)) state |= ios_base::badbit;
            for (; state == ios_base::goodbit && pad > 0; pad--) if (s.rdbuf()->sputc(s.fill()) == char_traits<C>::eof()) state |= ios_base::badbit;
            s.width(0);
        } catch (...) { s.setstate(ios_base::badbit, true); }
    }
    return s.setstate(state), s;
}
template <class C> basic_ostream<C>& endl(basic_ostream<C>& s) { return s.put(s.widen('\n')), s.flush(), s; }
inline ios_base& hex(ios_base& s) { return s.setf(ios_base::hex, ios_base::basefield), s; }
inline ios_base& fixed(ios_base& s) { return s.setf(ios_base::fixed, ios_base::floatfield), s; }
inline ios_base& boolalpha(ios_base& s) { return s.setf(ios_base::boolalpha), s; }

template <class C> class basic_stringbuf : public basic_streambuf<C> {
public:
    using Base = basic_streambuf<C>;
    using int_type = typename Base::int_type;
    using T = char_traits<C>;
    explicit basic_stringbuf(const C* text = nullptr) : _Seekhigh(nullptr), _Mystate(0) {
        if (!text) return;
        size_t n = 0;
        while (text[n]) n++;
        C* const p = static_cast<C*>(operator new(n * sizeof(C) + 1));
        memcpy(p, text, n * sizeof(C)), _Seekhigh = p + n, _Mystate = 1;
        Base::setg(p, p, _Seekhigh);
    }
    ~basic_stringbuf() noexcept override { if (_Mystate & 1) operator delete(Base::pptr() ? Base::pbase() : Base::eback()); }
    size_t copy(C* out) const {
        const C* const from = Base::pptr() ? Base::pbase() : Base::eback();
        const C* const to = Base::pptr() ? Base::pptr() < _Seekhigh ? _Seekhigh : Base::pptr() : Base::egptr();
        const size_t n = static_cast<size_t>(to - from);
        return n ? memcpy(out, from, n * sizeof(C)) : nullptr, out[n] = 0, n;
    }

protected:
    int_type overflow(int_type c = T::eof()) override {
        if (c == T::eof()) return 0;
        C* const at = Base::pptr();
        if (at && at < Base::epptr()) return *Base::_Pninc() = static_cast<C>(c), c;
        C* const from = Base::pbase();
        const size_t had = at ? static_cast<size_t>(Base::epptr() - from) : 0, room = had < 32 ? 32 : had * 2;
        C* const p = static_cast<C*>(operator new(room * sizeof(C)));
        if (had) memcpy(p, from, had * sizeof(C));
        _Seekhigh = p + had + 1;
        Base::setp(p, p + had, p + room), Base::setg(p, nullptr, p);
        if (_Mystate & 1) operator delete(from);
        _Mystate |= 1;
        return *Base::_Pninc() = static_cast<C>(c), c;
    }
    int_type underflow() override {
        C* const at = Base::gptr();
        if (!at) return T::eof();
        if (at < Base::egptr()) return T::to_int(*at);
        C* const out = Base::pptr();
        if (!out || (out <= at && _Seekhigh <= at)) return T::eof();
        if (_Seekhigh < out) _Seekhigh = out;
        return Base::setg(Base::eback(), Base::gptr(), _Seekhigh), T::to_int(*Base::gptr());
    }

private:
    C* _Seekhigh;
    int _Mystate;
};
template <class C> class basic_ostringstream : public basic_ostream<C> {
public:
    basic_ostringstream() : basic_ostream<C>(&_Stringbuffer) {}
    const basic_stringbuf<C>& buffer() const { return _Stringbuffer; }

private:
    basic_stringbuf<C> _Stringbuffer;
};
template <class C> class basic_istringstream : public basic_istream<C> {
public:
    explicit basic_istringstream(const C* text) : basic_istream<C>(&_Stringbuffer), _Stringbuffer(text) {}

private:
    basic_stringbuf<C> _Stringbuffer;
};
template <class C> class basic_stringstream : public basic_iostream<C> {
public:
    basic_stringstream() : basic_iostream<C>(&_Stringbuffer) {}

private:
    basic_stringbuf<C> _Stringbuffer;
};
static_check(sizeof(basic_stringbuf<char>) == 120 && sizeof(basic_stringstream<char>) == 248 && sizeof(basic_ostringstream<char>) == 232 && sizeof(basic_istringstream<char>) == 240);

template <class C> class basic_filebuf : public basic_streambuf<C> {
public:
    using Base = basic_streambuf<C>;
    using int_type = typename Base::int_type;
    using T = char_traits<C>;
    using Cvt = codecvt<C, char, _Mbstatet>;
    basic_filebuf() : _Myfile(nullptr) { init(nullptr, false); }
    ~basic_filebuf() noexcept override { if (_Closef) close(); }
    bool open(const char* name, int mode) {
        _iobuf* const f = _Myfile ? nullptr : _Fiopen(name, mode, 0x40);
        if (!f) return false;
        init(f, true);
        const Cvt& c = use_facet<Cvt>(Base::getloc());
        _Pcvt = c.always_noconv() ? nullptr : &c;
        if (_Pcvt) Base::_Init();
        return true;
    }
    bool close() { const bool ok = _Myfile && !fclose(_Myfile); return init(nullptr, false), ok; }

protected:
    int_type overflow(int_type c = T::eof()) override {
        if (c == T::eof()) return 0;
        if (Base::pptr() && Base::pptr() < Base::epptr()) return *Base::_Pninc() = static_cast<C>(c), c;
        if (!_Myfile) return T::eof();
        if (!_Pcvt) return fputc(static_cast<char>(c), _Myfile) == -1 ? T::eof() : c;
        const C one = static_cast<C>(c), *mid;
        char out[32], *to;
        const int answer = _Pcvt->out(_State, &one, &one + 1, mid, out, out + sizeof out, to);
        if (answer > codecvt_base::partial) return T::eof();
        const size_t n = static_cast<size_t>(to - out);
        return n && fwrite(out, 1, n, _Myfile) != n ? T::eof() : c;
    }
    int_type underflow() override {
        if (Base::gptr() && Base::gptr() < Base::egptr()) return T::to_int(*Base::gptr());
        const int_type c = uflow();
        return c == T::eof() ? c : (pbackfail(c), c);
    }
    int_type uflow() override {
        if (Base::gptr() && Base::gptr() < Base::egptr()) return T::to_int(*Base::_Gninc());
        if (!_Myfile) return T::eof();
        if (Base::eback() == &_Mychar) Base::setg(_Set_eback, _Set_eback, _Set_egptr);
        if (!_Pcvt) { const int c = fgetc(_Myfile); return c == -1 ? T::eof() : static_cast<int_type>(c); }
        char in[8];
        for (size_t n = 0; n < sizeof in;) {
            const int b = fgetc(_Myfile);
            if (b == -1) return T::eof();
            in[n++] = static_cast<char>(b);
            C out, *to;
            const char* mid;
            if (_Pcvt->in(_State, in, in + n, mid, &out, &out + 1, to) == codecvt_base::error) return T::eof();
            if (to != &out) {
                for (const char* p = in + n; p != mid;) ungetc(static_cast<unsigned char>(*--p), _Myfile);
                return T::to_int(out);
            }
            memmove(in, mid, n -= static_cast<size_t>(mid - in));
        }
        return T::eof();
    }
    int_type pbackfail(int_type c = T::eof()) override {
        if (Base::gptr() && Base::eback() < Base::gptr() && (c == T::eof() || static_cast<C>(c) == Base::gptr()[-1])) return Base::_Gndec(), c == T::eof() ? 0 : c;
        if (!_Myfile || c == T::eof()) return T::eof();
        if (!_Pcvt && ungetc(static_cast<unsigned char>(c), _Myfile) != -1) return c;
        if (Base::gptr() == &_Mychar) return T::eof();
        _Mychar = static_cast<C>(c);
        if (Base::eback() != &_Mychar) _Set_eback = Base::eback(), _Set_egptr = Base::egptr();
        return Base::setg(&_Mychar, &_Mychar, &_Mychar + 1), c;
    }
    int64_t xsputn(const C* s, int64_t n) override {
        if (_Pcvt || sizeof(C) > 1) return Base::xsputn(s, n);
        return static_cast<int64_t>(fwrite(s, 1, static_cast<size_t>(n), _Myfile));
    }
    int sync() override { return !_Myfile || fflush(_Myfile) >= 0 ? 0 : -1; }
    place seekoff(int64_t off, int way, int = 3) override {
        long long at;
        if (Base::gptr() == &_Mychar && way == ios_base::cur && !_Pcvt) off -= sizeof(C);
        if (!_Myfile || ((off || way != ios_base::cur) && _fseeki64(_Myfile, off, way)) || fgetpos(_Myfile, &at)) return -1;
        if (Base::eback() == &_Mychar) Base::setg(_Set_eback, _Set_eback, _Set_egptr);
        return at;
    }

private:
    void init(_iobuf* f, bool closes) {
        _Closef = closes, _Wrotesome = false;
        Base::_Init();
        if (f && sizeof(C) == 1) {
            char **base = nullptr, **next = nullptr;
            int* left = nullptr;
            _get_stream_buffer_pointers(f, &base, &next, &left);
            C **const b = reinterpret_cast<C**>(base), **const p = reinterpret_cast<C**>(next);
            Base::_Init(b, p, left, b, p, left);
        }
        _Myfile = f, _State = {}, _Pcvt = nullptr;
    }
    C *_Set_eback, *_Set_egptr;
    const Cvt* _Pcvt;
    C _Mychar;
    bool _Wrotesome;
    _Mbstatet _State;
    bool _Closef;
    _iobuf* _Myfile;
};
template <class C> class basic_ofstream : public basic_ostream<C> {
public:
    explicit basic_ofstream(const char* name, int mode = ios_base::out) : basic_ostream<C>(&_Filebuffer) { if (!_Filebuffer.open(name, mode | ios_base::out)) this->setstate(ios_base::failbit); }

private:
    basic_filebuf<C> _Filebuffer;
};
template <class C> class basic_ifstream : public basic_istream<C> {
public:
    explicit basic_ifstream(const char* name, int mode = ios_base::in) : basic_istream<C>(&_Filebuffer) { if (!_Filebuffer.open(name, mode | ios_base::in)) this->setstate(ios_base::failbit); }

private:
    basic_filebuf<C> _Filebuffer;
};
}
