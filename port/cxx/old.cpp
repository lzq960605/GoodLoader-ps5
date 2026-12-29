// The exception classes of msvcrt.dll, from before there was a namespace std. A program may derive from them, so they are whole classes with their own tables.
#include "std.h"

class API exception {
public:
    exception() : _m_what(nullptr), _m_doFree(0) {}
    exception(const char* const& what) : exception() { take(what); }
    exception(const char* const& what, int) : _m_what(what), _m_doFree(0) {} // a text that stays
    exception(const exception& o) : exception() { *this = o; }
    exception& operator=(const exception& o) {
        if (this == &o) return *this;
        if (_m_doFree) free(const_cast<char*>(_m_what));
        _m_what = o._m_what, _m_doFree = 0;
        if (o._m_doFree) take(o._m_what);
        return *this;
    }
    virtual ~exception() { if (_m_doFree) free(const_cast<char*>(_m_what)); }
    virtual const char* what() const { return _m_what ? _m_what : "Unknown exception"; }

private:
    void take(const char* s) {
        const size_t n = s ? strlen(s) + 1 : 0;
        char* const p = n ? static_cast<char*>(malloc(n)) : nullptr;
        if (p) _m_what = static_cast<const char*>(memcpy(p, s, n)), _m_doFree = 1;
    }
    const char* _m_what;
    int _m_doFree;
};
static_check(sizeof(exception) == 24);
class API bad_cast : public exception {
public:
    bad_cast(const char* const& what) : exception(what) {}
    bad_cast(const char* what = "bad cast") : exception(what) {}
    bad_cast(const bad_cast& o) : exception(o) {}
    bad_cast& operator=(const bad_cast& o) { return exception::operator=(o), *this; }
    ~bad_cast() override {}

private:
    bad_cast(const char* const* what) : exception(*what, 0) {}
};
class API bad_typeid : public exception {
public:
    bad_typeid(const char* what = "bad typeid") : exception(what) {}
    bad_typeid(const bad_typeid& o) : exception(o) {}
    bad_typeid& operator=(const bad_typeid& o) { return exception::operator=(o), *this; }
    ~bad_typeid() override {}
};
class API __non_rtti_object : public bad_typeid {
public:
    __non_rtti_object(const char* what) : bad_typeid(what) {}
    __non_rtti_object(const __non_rtti_object& o) : bad_typeid(o) {}
    __non_rtti_object& operator=(const __non_rtti_object& o) { return bad_typeid::operator=(o), *this; }
    ~__non_rtti_object() override {}
};
using Handler = void (*)();
namespace std { Handler set_new_handler(Handler); }
API Handler set_new_handler(Handler f) { return std::set_new_handler(f); }
