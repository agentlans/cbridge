#include "kvpp.hpp"

#include <cstdio>
#include <cstring>

#define REQUIRE(...) \
    do { if (!(__VA_ARGS__)) { std::printf("line %d: %s\n", __LINE__, #__VA_ARGS__); return 1; } } while (0)

int main() {
    auto failed = kvpp::store::open("");
    REQUIRE(!failed && failed.error().message == "empty path");

    auto opened = kvpp::store::open("demo");
    REQUIRE(opened);
    kvpp::store db = std::move(opened).value();
    REQUIRE(db.get("shape").value() == "dodecahedron");
    REQUIRE(db.get("nope").error().reason == cbridge::fill_failure::c_error);

    auto print = [&](const char* key) {
        std::printf("%s = %s\n", key, db.get(key).value().c_str());
        return 0;
    };
    REQUIRE(db.for_each(print));

    auto stop = [](const char* key) { return std::strcmp(key, "shape") == 0; };
    REQUIRE(db.for_each(stop).error().message == "stopped by visitor");

#if CBRIDGE_HAS_EXCEPTIONS
    auto throws = [](const char*) -> int { throw 7; };
    int caught = 0;
    try {
        (void)db.for_each(throws);
    } catch (int e) {
        caught = e;
    }
    REQUIRE(caught == 7);
#endif
}
