#include <cbridge/core/checked_cast.hpp>
int main() { return cbridge::checked_cast<int>(7L) == 7 ? 0 : 1; }
