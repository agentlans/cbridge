#include "odr.inc"
int other_unit(cbridge::zstring_view s) {
    return static_cast<int>(cbridge::make_zstring(s.view()).value().size());
}
