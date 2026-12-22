// Drives fill with an arbitrary probe sequence and checks its limits.
#ifndef CBRIDGE_TESTS_FUZZ_FILL_BODY_HPP
#define CBRIDGE_TESTS_FUZZ_FILL_BODY_HPP
#include <cbridge/data/fill.hpp>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

template<class Buffer>
bool fuzz_fill_one(const unsigned char* data, std::size_t size) {
    auto byte = [&]() -> unsigned {
        if (size == 0) return 0;
        --size;
        return *data++;
    };
    cbridge::fill_limits limits;
    limits.initial = byte();
    limits.max = byte() * 16u;
    limits.attempts = byte() % 12;
    const unsigned allowed = limits.attempts ? limits.attempts : 1;
    unsigned calls = 0;
    std::size_t last = 0;
    bool ok = true;
    std::size_t written = 0;

    auto r = cbridge::fill<Buffer, int>(
        [&](cbridge::buffer_view<typename Buffer::value_type> out) {
            if (calls++ && out.size <= last) ok = false;  // every retry offers more
            last = out.size;
            if (out.size > limits.max) ok = false;
            for (auto& e : out) e = 'x';  // the sanitizers check that all of it is writable
            const auto state = static_cast<cbridge::probe_state>(byte() % 4);  // 3 is invalid
            std::size_t n = byte() * (byte() % 40);
            if (byte() == 7) n = static_cast<std::size_t>(-1) - byte();
            written = n;
            return cbridge::probe<int>{state, n, static_cast<int>(state)};
        },
        limits);
    if (calls == 0 || calls > allowed) ok = false;
    if (r && (r.value().size() != written || written > last)) ok = false;
    if (r)
        for (auto e : r.value())
            if (e != 'x') ok = false;
    return ok;
}

inline bool fuzz_fill(const unsigned char* data, std::size_t size) {
    return fuzz_fill_one<std::string>(data, size) && fuzz_fill_one<std::vector<char>>(data, size);
}
#endif
