// The wrapper from section 13 of the specification, unchanged.
#ifndef KVPP_HPP
#define KVPP_HPP

#include <cbridge/callback/callback_ref.hpp>
#include <cbridge/data/fill.hpp>
#include <cbridge/error/check.hpp>
#include <cbridge/error/error.hpp>
#include <cbridge/resource/acquire.hpp>
#include <cbridge/resource/owned.hpp>

#include <string>
#include <utility>

#include "kv.h"

namespace kvpp {
inline void close_kv(kv* p) noexcept { kv_close(p); }
using handle = cbridge::owned<kv, close_kv>;
using error  = cbridge::error<int>;

struct status_policy {
    using status_type = int;
    using error_type  = kvpp::error;
    static bool ok(int rc) noexcept { return rc == KV_OK; }
    static error_type capture(int rc, const kv* db) noexcept {
        return cbridge::make_error(rc, db ? kv_errmsg(db) : "open failed");
    }
};

class store {
public:
    static cbridge::result<store, error> open(const std::string& path) {
        // The handle is owned even when kv_open reports failure.
        auto [rc, db] = cbridge::acquire<handle>(
            [&](kv** out) { return kv_open(path.c_str(), out); });
        auto ok = cbridge::check<status_policy>(rc, db.get());
        if (!ok) return cbridge::failure{std::move(ok).error()};
        return store{std::move(db)};
    }

    cbridge::result<std::string, cbridge::fill_error<int>>
    get(const std::string& key) {
        return cbridge::fill<std::string, int>(
            [&](cbridge::buffer_view<char> out) {
                std::size_t len = out.size;
                int rc = kv_get(db_.get(), key.c_str(), out.data, &len);
                auto state = rc == KV_OK        ? cbridge::probe_state::done
                           : rc == KV_TOO_SMALL ? cbridge::probe_state::grow
                                                : cbridge::probe_state::failed;
                return cbridge::probe<int>{state, len, rc};
            });
    }

    // visit(const char* key) returns nonzero to stop.
    template<class F>
    cbridge::result<void, error> for_each(F& visit) {
        auto stop = []() noexcept { return 1; };
        auto cb = cbridge::make_callback_ref<int(void*, const char*), 0>(visit, stop);
        int rc = kv_foreach(db_.get(), cb.function(), cb.context());
        cb.rethrow_if_failed();  // before interpreting rc
        return cbridge::check<status_policy>(rc, db_.get());
    }

    kv* native_handle() const noexcept { return db_.get(); }

private:
    explicit store(handle db) noexcept : db_(std::move(db)) {}
    handle db_;
};
}  // namespace kvpp

#endif
