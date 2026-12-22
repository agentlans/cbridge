// Output parameters and partially written buffers. This is the part of the suite that runs
// under MemorySanitizer, so it avoids std::string, whose code is in the uninstrumented
// standard library.
#include <cbridge/data/fill.hpp>
#include <cbridge/data/struct.hpp>
#include <cbridge/resource/acquire.hpp>
#include <cbridge/resource/owned.hpp>

#include <vector>

#include "fuzz_fill_body.hpp"
#include "harness.hpp"
using namespace cbridge;

static void close_db(fk_db* db) noexcept { fk_close(db); }
using db_ptr = owned<fk_db, close_db>;

TEST(untouched_output_is_empty) {
    auto [rc, db] = acquire<db_ptr>([](fk_db** out) { return fk_open(nullptr, out); });
    CHECK(rc == FK_ERR && !db);
}

TEST(buffer_contents_are_initialized) {
    auto [rc, db] = acquire<db_ptr>([](fk_db** out) { return fk_open("x", out); });
    CHECK(rc == FK_OK);
    fk_set_value(db.get(), "abcdef", 6);
    fk_db* raw = db.get();
    fill_limits limits;
    limits.initial = 100;
    auto r = fill<std::vector<char>, int>(
        [raw](buffer_view<char> out) {
            std::size_t len = out.size;
            const int status = fk_get(raw, out.data, &len);
            return probe<int>{status == FK_OK ? probe_state::done : probe_state::grow, len, status};
        },
        limits);
    CHECK(r && r.value().size() == 6);
    int sum = 0;
    for (char c : r.value()) sum += c;
    CHECK(sum == 'a' + 'b' + 'c' + 'd' + 'e' + 'f');
}

TEST(sized_struct_is_initialized) {
    auto info = init_sized<fk_info, &fk_info::cb>();
    CHECK(fk_get_info(&info) == FK_OK && info.value == 42);
}

TEST(random_probe_sequences) {
    unsigned x = 88172645u;
    unsigned char bytes[64];
    for (int i = 0; i < 5000; ++i) {
        for (auto& b : bytes) b = static_cast<unsigned char>((x = x * 1664525u + 1013904223u) >> 24);
        CHECK(fuzz_fill_one<std::vector<char>>(bytes, sizeof bytes));
    }
}
