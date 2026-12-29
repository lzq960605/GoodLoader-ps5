// A mod as anybody writes it, with the whole standard library, built by GCC for Windows (its own C++ library inside, the C runtime from ucrtbase.dll). What it uses of
// the C runtime and of kernel32 is what the library's authors found there on Windows. Every case leaves a text and says which one Windows leaves.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <iomanip>
#include <iostream>
#include <latch>
#include <map>
#include <mutex>
#include <print>
#include <random>
#include <regex>
#include <semaphore>
#include <shared_mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <cinttypes>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>

namespace fs = std::filesystem;
using namespace std::chrono_literals;
static std::string g_text;
template <class... A> static void tell(std::format_string<A...> f, A&&... a) { g_text += std::format(f, std::forward<A>(a)...); }

static void texts() {
    tell("{:>8.3f}|{:<6}|{:^7}|{:#x}|{:08b}|{:+d}|{}", 3.14159, "ab", "mid", 255, 37, 5, true);
    std::ostringstream s;
    s << std::setw(6) << std::setfill('*') << 42 << ' ' << std::hex << std::showbase << 255 << ' ' << std::fixed << std::setprecision(2) << 2.71828 << ' ' << std::scientific << 12345.678;
    g_text += "|" + s.str() + "|" + std::to_string(-7) + std::to_string(2.5);
    tell("|{} {}", std::stoi("  -42x"), std::stod("1.5e3"));
    try { (void)std::stod("1e999"); tell("?"); } catch (const std::out_of_range&) { tell(" range"); }
    try { (void)std::stoi("x"); tell("?"); } catch (const std::invalid_argument&) { tell(" invalid"); }
}
static void streams() {
    { std::ofstream f("mods/gcc.txt"); f << "first line\n" << 17 << ' ' << 2.25 << "\nza\xc5\xbc\n"; tell("{}", f.good()); }
    std::ifstream f("mods/gcc.txt");
    std::string line;
    int n = 0;
    double d = 0;
    std::getline(f, line), f >> n >> d, tell(",{},{},{}", line, n, d);
    f.ignore(), std::getline(f, line), tell(",{},{}", line.size(), f.peek() == EOF);
    f.clear(), f.seekg(0, std::ios::end), tell(",{}", static_cast<long long>(f.tellg())), f.close();
    { std::fstream g("mods/gcc.txt", std::ios::in | std::ios::out | std::ios::binary); g.seekp(6), g << "LINE", g.seekg(0), std::getline(g, line), tell(",{}", line == "first LINE\r"); }
    { std::ofstream a("mods/gcc.txt", std::ios::app); a << "more"; }
    std::ifstream whole("mods/gcc.txt", std::ios::binary);
    tell(",{}", std::string(std::istreambuf_iterator<char>(whole), {}).size());
}
static void n_left(std::error_code& e) { // folders stay when they are empty
    int n = 0;
    for (const auto& x : fs::recursive_directory_iterator("mods/tree")) n += x.is_directory();
    tell(",{},{}", n, !fs::remove("mods/tree/a", e) && e);
}
static void folders() {
    fs::remove_all("mods/tree");
    tell("{}", fs::create_directories("mods/tree/a/b"));
    std::ofstream("mods/tree/one.txt") << "1234567890", std::ofstream("mods/tree/a/two.bin") << "x", std::ofstream("mods/tree/a/b/three.ini") << "k=v";
    std::vector<std::string> all;
    for (const auto& e : fs::recursive_directory_iterator("mods/tree")) all.push_back(e.path().filename().string() + (e.is_directory() ? "/" : ""));
    std::sort(all.begin(), all.end());
    for (const auto& s : all) tell(" {}", s);
    tell(",{},{}", fs::file_size("mods/tree/one.txt"), fs::exists("mods/tree/none"));
    fs::copy_file("mods/tree/one.txt", "mods/tree/copy.txt"), fs::rename("mods/tree/copy.txt", "mods/tree/moved.txt");
    std::error_code e;
    tell(",{},{}", fs::exists("mods/tree/moved.txt"), fs::copy_file("mods/tree/one.txt", "mods/tree/moved.txt", e) ? "?" : e == std::errc::file_exists ? "there" : e.message());
    const auto when = fs::file_time_type::clock::now() - 48h;
    fs::last_write_time("mods/tree/one.txt", when), tell(",{}", std::abs((fs::last_write_time("mods/tree/one.txt") - when) / 1s) < 2);
    tell(",{},{}", fs::absolute("mods/x.txt").string(), fs::temp_directory_path().string());
    tell(",{},{}", fs::is_directory("mods/tree/a"), fs::space("mods").available > 0);
    fs::create_directory("mods/tree/empty"), fs::remove("mods/tree/a/two.bin"), fs::remove("mods/tree/a/b/three.ini"), n_left(e);
    fs::resize_file("mods/tree/one.txt", 4), tell(",{}", fs::file_size("mods/tree/one.txt"));
    const auto gone = fs::remove_all("mods/tree");
    tell(",{},{}", gone, fs::exists("mods/tree"));
    (void)fs::file_size("mods/none", e), tell(",{}", e == std::errc::no_such_file_or_directory);
}
struct Local { int v = 5; ~Local() { v = 0; } };
static thread_local Local t_local;
static void threads() {
    std::mutex m;
    std::condition_variable c;
    std::vector<int> queue;
    int sum = 0;
    bool over = false;
    std::thread taker([&] { std::unique_lock l(m); for (;;) { c.wait(l, [&] { return over || !queue.empty(); }); if (queue.empty()) return; sum += queue.back(), queue.pop_back(); } });
    std::vector<std::thread> givers;
    for (int i = 0; i < 3; i++) givers.emplace_back([&, i] { for (int k = 0; k < 10; k++) { { std::lock_guard l(m); queue.push_back(i * 10 + k); } c.notify_one(); if (k % 4 == 0) std::this_thread::sleep_for(1ms); } t_local.v++; });
    for (auto& t : givers) t.join();
    { std::lock_guard l(m); over = true; }
    c.notify_all(), taker.join(), tell("{},{}", sum, t_local.v);
    auto later = std::async(std::launch::async, [](int v) { std::this_thread::sleep_for(2ms); return v * 2; }, 21);
    auto fails = std::async(std::launch::async, []() -> int { throw std::runtime_error("from a thread"); });
    tell(",{}", later.get());
    try { fails.get(); } catch (const std::runtime_error& e) { tell(",{}", e.what()); }
    std::counting_semaphore<4> gate(0);
    std::latch ready(2);
    std::atomic<int> count{0};
    { std::jthread a([&](std::stop_token s) { gate.acquire(), ready.count_down(); while (!s.stop_requested()) count++, std::this_thread::yield(); }), b([&] { gate.acquire(), ready.count_down(); }); gate.release(2), ready.wait(); std::this_thread::sleep_for(1ms); }
    std::shared_mutex rw;
    std::once_flag once;
    int ran = 0;
    std::thread r1([&] { std::shared_lock l(rw); std::call_once(once, [&] { ran++; }); }), r2([&] { std::unique_lock l(rw); std::call_once(once, [&] { ran++; }); });
    r1.join(), r2.join();
    std::timed_mutex slow;
    slow.lock();
    bool got = true;
    std::thread([&] { got = slow.try_lock_for(3ms); }).join();
    tell(",{},{},{}", count > 0, ran, got);
}
static void times() {
    const auto a = std::chrono::steady_clock::now();
    std::this_thread::sleep_for(3ms);
    tell("{}", std::chrono::steady_clock::now() - a >= 2ms); // the clock here has whole milliseconds
    const std::time_t t = 1798822800; // 2027-01-01 17:00:00 UTC
    char s[64];
    std::strftime(s, sizeof s, "%Y-%m-%d %H:%M:%S %a %j", std::gmtime(&t)), tell(",{}", s);
    std::tm back = *std::localtime(&t);
    tell(",{},{}", std::mktime(&back) == t, std::format("{:%F %T}", std::chrono::sys_seconds{std::chrono::seconds{t}}));
    std::ostringstream o;
    o << std::put_time(&back, "%d.%m.%y"), tell(",{}", o.str());
    std::tm read{};
    std::istringstream("2026-12-28 21:30") >> std::get_time(&read, "%Y-%m-%d %H:%M"), tell(",{} {}", read.tm_mday, read.tm_hour);
    tell(",{}", std::abs(std::time(nullptr) - std::chrono::system_clock::to_time_t(std::chrono::system_clock::now())) <= 1);
}
static void library() {
    std::smatch m;
    const std::string s = "speed=120; gear=4";
    tell("{}", std::regex_search(s, m, std::regex(R"((\w+)=(\d+);)")) ? m[1].str() + m[2].str() : "?");
    std::random_device device;
    std::mt19937 fixed(5489);
    fixed.discard(9999), tell(",{},{}", fixed(), device() != device());
    std::map<std::string, int> words;
    for (std::istringstream in("a b a c a"); std::string(1, ' ') != "" && in;) { std::string w; if (in >> w) words[w]++; }
    tell(",{},{:.6f},{:.4f}", words["a"], std::tgamma(5.5), std::hypot(3.0, 4.0));
}
static void c_functions() {
    char b[200];
    int n = 0;
    double d = 0;
    std::snprintf(b, sizeof b, "%5d|%-5s|%08.3f|%x|%" PRId64 "|%zu|%c|%%|%e", 42, "ab", 3.14159, 255, INT64_C(-1234567890123), sizeof b, 'z', 12345.678), tell("{}", b);
    tell("|{} {} {}", std::sscanf("17 2.5 rest", "%d %lf %s", &n, &d, b), n, b);
    std::FILE* f = std::fopen("mods/c.txt", "w+");
    std::fprintf(f, "%s %d\n", "line", 1), std::fputs("two\n", f), std::rewind(f);
    int k = 0;
    while (std::fgets(b, sizeof b, f)) k++;
    tell("|{} {} {}", k, std::ftell(f), std::feof(f) != 0), std::fclose(f);
    tell("|{}", std::fopen("mods/none/none.txt", "r") ? "?" : std::strerror(errno));
    wchar_t w[50];
    std::swprintf(w, 50, L"%ls-%d", L"wide", 7), std::wcstombs(b, w, sizeof b), tell("|{}", b);
    int list[] = {5, 3, 9, 1};
    std::qsort(list, 4, sizeof *list, [](const void* x, const void* y) { return *static_cast<const int*>(x) - *static_cast<const int*>(y); });
    const int key = 9;
    tell("|{}{}{}", list[0], list[3], std::bsearch(&key, list, 4, sizeof *list, [](const void* x, const void* y) { return *static_cast<const int*>(x) - *static_cast<const int*>(y); }) != nullptr);
    tell("|{} {}", std::getenv("APPDATA") != nullptr, std::strtoul("0xff", nullptr, 0));
}
static void console() {
    std::cout << "gcc says " << 1 << std::endl, std::printf("gcc prints %d\n", 2), std::fflush(stdout), std::cerr << "gcc errs\n", std::println("gcc {}", "println"), std::wcout << L"gcc wide" << std::endl;
    tell("{}", std::cout.good() && std::wcout.good());
}
static void exceptions() {
    std::exception_ptr kept;
    try { try { throw std::logic_error("inner"); } catch (...) { std::throw_with_nested(std::runtime_error("outer")); } } catch (...) { kept = std::current_exception(); }
    try { std::rethrow_exception(kept); } catch (const std::exception& e) { tell("{}", e.what()); try { std::rethrow_if_nested(e); } catch (const std::exception& i) { tell("/{}", i.what()); } }
    try { (void)std::vector<int>().at(3); } catch (const std::out_of_range&) { tell(",range"); }
    try { throw std::system_error(std::make_error_code(std::errc::permission_denied), "open"); } catch (const std::system_error& e) { tell(",{}", e.what()); }
}

static const struct { const char *name, *want; void (*run)(); } kCases[] = {
    {"texts", "   3.142|ab    |  mid  |0xff|00100101|+5|true|****42 0xff 2.72 1.23e+04|-72.500000|-42 1500 range invalid", texts}, {"streams", "true,first line,17,2.25,4,true,27,true,31", streams},
    {"folders", "true a/ b/ one.txt three.ini two.bin,10,false,true,there,true,C:\\GoodLoader\\mods\\x.txt,C:\\GoodLoader\\temp\\,true,true,3,true,4,6,false,true", folders}, {"threads", "435,5,42,from a thread,true,1,false", threads},
    {"times", "true,2027-01-01 17:00:00 Fri 001,true,2027-01-01 17:00:00,01.01.27,28 21,true", times}, {"library", "speed120,4123659995,true,3,52.342778,5.0000", library},
    {"C functions", "   42|ab   |0003.142|ff|-1234567890123|200|z|%|1.234568e+04|3 17 rest|2 13 true|No such file or directory|wide-7|19true|true 255", c_functions}, {"console", "true", console}, {"exceptions", "outer/inner,range,open: Permission denied", exceptions},
};
#define EXPORT extern "C" __declspec(dllexport)
EXPORT int cxx_count() { return sizeof kCases / sizeof *kCases; }
EXPORT const char* cxx_name(int i) { return kCases[i].name; }
EXPORT const char* cxx_want(int i) { return kCases[i].want; }
EXPORT const char* cxx_run(int i) {
    g_text.clear();
    try { kCases[i].run(); } catch (const std::exception& e) { g_text += std::string(" THROWN ") + e.what(); }
    return g_text.c_str();
}
EXPORT const char* cxx_said() { return "gcc says 1\ngcc prints 2\ngcc errs\ngcc println\ngcc wide\n"; }
