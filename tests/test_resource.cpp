#include <cbridge/resource/acquire.hpp>
#include <cbridge/resource/owned.hpp>
#include <cbridge/resource/pinned.hpp>
#include <cbridge/resource/ref_ptr.hpp>
#include <cbridge/resource/unique_resource.hpp>

#include <cerrno>
#include <memory>
#include <vector>

#include "harness.hpp"
using namespace cbridge;

static void close_db(fk_db* db) noexcept { fk_close(db); }
using db_ptr = owned<fk_db, close_db>;
static_assert(sizeof(db_ptr) == sizeof(void*));
static_assert(!std::is_copy_constructible_v<db_ptr>);

struct fd_traits {
    using handle_type = int;
    static int invalid() noexcept { return -1; }
    static bool is_valid(int fd) noexcept { return fd >= 0; }
    static int close(int fd) noexcept { return fk_fd_close(fd); }
};
using fd = unique_resource<fd_traits>;
using fd_ref = borrowed_handle<fd_traits>;
static_assert(sizeof(fd) == sizeof(int));
static_assert(!std::is_copy_constructible_v<fd> && !std::is_copy_assignable_v<fd>);
static_assert(std::is_nothrow_move_constructible_v<fd> && std::is_nothrow_move_assignable_v<fd>);
static_assert(!std::is_convertible_v<int, fd>);
static_assert(std::is_convertible_v<fd&, fd_ref> && std::is_convertible_v<const fd&, fd_ref>);
static_assert(!std::is_convertible_v<fd, fd_ref>);
static_assert(std::is_trivially_copyable_v<fd_ref>);

struct node_refs {
    static void retain(fk_node* n) noexcept { fk_node_retain(n); }
    static void release(fk_node* n) noexcept { fk_node_release(n); }
};
using node_ptr = ref_ptr<fk_node, node_refs>;
static_assert(sizeof(node_ptr) == sizeof(void*));
static_assert(std::is_nothrow_copy_constructible_v<node_ptr>);
static_assert(!std::is_convertible_v<fk_node*, node_ptr>);

static void end_state(fk_state* s) noexcept { fk_state_end(s); }
using state = pinned<fk_state, end_state>;
static_assert(!std::is_move_constructible_v<state> && !std::is_copy_constructible_v<state>);
static_assert(!std::is_move_assignable_v<state>);

TEST(owned_releases_once) {
    fk_db* raw = nullptr;
    CHECK(fk_open("x", &raw) == FK_OK);
    db_ptr a(raw);
    db_ptr b = std::move(a);
    CHECK(!a && b.get() == raw);
    db_ptr empty;  // must not call fk_close(NULL)
}

TEST(unique_resource_lifecycle) {
    const int base = fk_live();
    fd a(fk_fd_open());
    fd b(fk_fd_open());
    CHECK(a && b && fk_live() == base + 2);
    a = std::move(b);
    CHECK(fk_live() == base + 1 && !b);
    fd& alias = a;
    a = std::move(alias);
    CHECK(a && fk_live() == base + 1);
    swap(a, b);
    CHECK(!a && b);
    fd_ref r = b;
    CHECK(r && r.get() == b.get());
    CHECK(!fd_ref());
    const int raw = b.release();
    CHECK(!b && fk_live() == base + 1);
    b.reset(raw);
    b.reset(fk_fd_open());
    CHECK(fk_live() == base + 1);
    b.reset();
    CHECK(fk_live() == base);
}

TEST(unique_resource_close_reports) {
    fd a(fk_fd_open());
    CHECK(a.close() == 0 && !a);
    a.reset(fk_fd_open());
    fk_fail_at(1);
    CHECK(a.close() == -1 && errno == EIO);
    CHECK(!a);  // consumed: the destructor does not retry
}

TEST(ref_ptr_counts) {
    node_ptr a{adopt, fk_node_create()};
    fk_node* raw = a.get();
    CHECK(fk_node_refs(raw) == 1);
    {
        node_ptr b = a;
        CHECK(fk_node_refs(raw) == 2 && a == b);
        node_ptr c = std::move(b);
        CHECK(fk_node_refs(raw) == 2 && !b);
        c = a;
        CHECK(fk_node_refs(raw) == 2);
        node_ptr& alias = c;
        c = alias;
        c = std::move(alias);
        CHECK(fk_node_refs(raw) == 2 && c.get() == raw);
        c.reset(retain, raw);
        CHECK(fk_node_refs(raw) == 2);
    }
    CHECK(fk_node_refs(raw) == 1);
    node_ptr child{retain, fk_node_child(raw)};
    a.reset();
    CHECK(fk_node_refs(child.get()) == 1);  // outlives its parent
    fk_node* released = child.release();
    CHECK(!child);
    child.reset(adopt, released);
    node_ptr empty;
    node_ptr copy = empty;  // must not retain null
    swap(copy, child);
    CHECK(copy != child && copy.get() == released);
}

TEST(pinned_ends_only_after_success) {
    auto init = [](fk_state* s) { return fk_state_init(s); };
    auto ok = [](int rc) noexcept { return rc == FK_OK; };
    {
        state s;
        CHECK(!s && s->self == nullptr && s->config == 0);
        fk_fail_at(1);
        CHECK(s.init(init, ok) == FK_ERR && !s);
        CHECK(s->config == -1);  // left for diagnosis
        s->config = 5;
        CHECK(s.init(init, ok) == FK_OK && s);
        CHECK(s->config == 5 && s->self == s.get());
        s.end();
        CHECK(!s);
        s.init([](fk_state* p) { fk_state_init_void(p); });
        CHECK(s);
    }
    {
        state s;
        (void)s.init(init, ok);
        fk_state_end(s.release());
    }
    auto movable = std::make_unique<state>();
    CHECK(movable->init(init, ok) == FK_OK);
    auto moved = std::move(movable);
}

TEST(acquire_adopts_whatever_the_status) {
    auto open = [](fk_db** out) { return fk_open("x", out); };
    {
        auto [rc, db] = acquire<db_ptr>(open);
        CHECK(rc == FK_OK && db);
    }
    {
        fk_fail_at(1);
        auto [rc, db] = acquire<db_ptr>(open);
        CHECK(rc == FK_ERR && db);
    }
    {
        auto [rc, db] = acquire<db_ptr>([](fk_db** out) { return fk_open(nullptr, out); });
        CHECK(rc == FK_ERR && !db);
    }
    {
        auto [rc, h] = acquire<fd>([](int* out) { return (*out = fk_fd_open()) >= 0; });
        CHECK(rc && h);
    }
    {
        auto [rc, n] = acquire<node_ptr>(fk_node_open);
        CHECK(rc == FK_OK && fk_node_refs(n.get()) == 1);
    }
}

// Several acquisitions, failing at each in turn; the harness checks nothing stays alive.
static bool build_all() {
    auto a = acquire<db_ptr>([](fk_db** out) { return fk_open("x", out); });
    if (a.status != FK_OK) return false;
    fd b(fk_fd_open());
    if (!b) return false;
    node_ptr c{adopt, fk_node_create()};
    if (!c) return false;
    state d;
    return d.init(fk_state_init, [](int rc) noexcept { return rc == FK_OK; }) == FK_OK;
}
TEST(fault_at_every_acquisition) {
    const int base = fk_live();
    int failed = 0;
    for (int n = 1;; ++n) {
        fk_fail_at(n);
        const bool ok = build_all();
        CHECK(fk_live() == base);
        if (ok) break;
        ++failed;
    }
    fk_fail_at(0);
    CHECK(failed == 4);
}

TEST(owners_do_not_allocate) {
    const long before = harness::allocations();
    CHECK(build_all());
    CHECK(harness::allocations() == before);
}

#if CBRIDGE_HAS_EXCEPTIONS
TEST(owners_release_on_unwind) {
    const int base = fk_live();
    try {
        fd a(fk_fd_open());
        node_ptr n{adopt, fk_node_create()};
        state s;
        (void)s.init(fk_state_init, [](int rc) noexcept { return rc == FK_OK; });
        throw 1;
    } catch (int) {
    }
    CHECK(fk_live() == base);
}
#endif

#if defined(__cpp_lib_out_ptr)
TEST(out_ptr_interoperation) {
    db_ptr db;
    CHECK(fk_open("x", std::out_ptr(db)) == FK_OK);
    CHECK(db);
    node_ptr n;
    CHECK(fk_node_open(std::out_ptr(n, adopt)) == FK_OK);
    CHECK(n && fk_node_refs(n.get()) == 1);
}
#endif
