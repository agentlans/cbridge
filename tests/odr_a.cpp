#include "odr.inc"
int other_unit(cbridge::zstring_view s);
int main() { return static_cast<std::size_t>(other_unit("ab")) ==
                       cbridge::make_zstring("ab").value().size()
                    ? 0 : 1; }
