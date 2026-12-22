#include <cbridge/core/checked_cast.hpp>
#include <cbridge/data/fill.hpp>
#include <cbridge/resource/pinned.hpp>

#include <zlib.h>

#include <string>

#include "harness.hpp"
using namespace cbridge;

static void end_deflate(z_stream* s) noexcept { deflateEnd(s); }
static void end_inflate(z_stream* s) noexcept { inflateEnd(s); }
static constexpr auto z_ok = [](int rc) noexcept { return rc == Z_OK; };

TEST(zlib_round_trip) {
    std::string text;
    for (int i = 0; i < 5000; ++i) text += std::to_string(i);

    pinned<z_stream, end_deflate> out;
    CHECK(out.init([](z_stream* s) { return deflateInit(s, 6); }, z_ok) == Z_OK);
    std::string packed(deflateBound(out.get(), static_cast<uLong>(text.size())), '\0');
    out->next_in = reinterpret_cast<Bytef*>(text.data());
    out->avail_in = checked_cast<uInt>(text.size()).value();
    out->next_out = reinterpret_cast<Bytef*>(packed.data());
    out->avail_out = checked_cast<uInt>(packed.size()).value();
    CHECK(deflate(out.get(), Z_FINISH) == Z_STREAM_END);
    packed.resize(out->total_out);
    CHECK(packed.size() < text.size());

    // uncompress says only Z_BUF_ERROR when the buffer is too small.
    auto unpacked = fill<std::string, int>([&](buffer_view<char> buf) {
        if (buf.empty()) return probe<int>{probe_state::grow, packed.size() * 2, Z_BUF_ERROR};
        auto len = static_cast<uLongf>(buf.size);
        const int rc = uncompress(reinterpret_cast<Bytef*>(buf.data), &len,
                                  reinterpret_cast<const Bytef*>(packed.data()),
                                  static_cast<uLong>(packed.size()));
        if (rc == Z_BUF_ERROR) return probe<int>{probe_state::grow, 0, rc};
        return probe<int>{rc == Z_OK ? probe_state::done : probe_state::failed, len, rc};
    });
    CHECK(unpacked && unpacked.value() == text);

    pinned<z_stream, end_inflate> bad;
    CHECK(bad.init([](z_stream* s) { return inflateInit2(s, 99); }, z_ok) == Z_STREAM_ERROR);
    CHECK(!bad);
}
