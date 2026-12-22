#!/bin/sh
# Builds and tests every configuration available on this machine, several at a time.
# Usage: tests/matrix.sh [build-root [regex]]   the regex selects from lines such as
#   g++ 17 Debug ON address,undefined   (compiler, standard, build type, exceptions, sanitizers)
#   JOBS         parallel compile jobs per configuration (default 4)
#   CLANG_FLAGS  extra flags for clang. By default, if clang++ cannot link a C++ program on its
#                own, it is pointed at the standard library of g++.
root=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$root/build/matrix}
mkdir -p "$out"

if [ -z "${CLANG_FLAGS:-}" ] && command -v clang++ >/dev/null && command -v g++ >/dev/null; then
    links() { printf '#include <string>\nint main() {}\n' | clang++ "$@" -x c++ - -o "$out/probe" 2>/dev/null; }
    gcc_dir=--gcc-install-dir=$(dirname "$(g++ -print-libgcc-file-name)")
    if ! links && links "$gcc_dir"; then CLANG_FLAGS=$gcc_dir; fi
    rm -f "$out/probe"
fi
export root out JOBS="${JOBS:-4}" CLANG_FLAGS="${CLANG_FLAGS:-}"

configurations() {
    for cxx in g++ clang++; do
        command -v $cxx >/dev/null || continue
        for std in 17 20 23; do
            for type in Debug Release; do
                echo "$cxx $std $type ON"
                echo "$cxx $std $type OFF"
            done
            echo "$cxx $std Debug ON address,undefined"
        done
        echo "$cxx 17 Debug ON thread"
        [ $cxx = clang++ ] && echo "$cxx 17 Debug OFF memory"
    done
}

cores=$(nproc 2>/dev/null || echo 4)
slots=$((cores / JOBS))
[ "$slots" -ge 1 ] || slots=1

configurations | grep -E -e "${2:-.}" | xargs -P "$slots" -L 1 sh -c '
    cxx=$1 std=$2 type=$3 exceptions=$4 sanitize=$5
    name=$cxx-$std-$type-exceptions-$exceptions${sanitize:+-$sanitize}
    dir=$out/$name log=$out/$name.log wrap=
    case $cxx in g++) cc=gcc flags= ;; *) cc=clang flags=$CLANG_FLAGS ;; esac
    # These sanitizers need a predictable address layout on recent kernels.
    case $sanitize in thread|memory) command -v setarch >/dev/null && wrap="setarch -R" ;; esac
    if cmake -S "$root" -B "$dir" -DCMAKE_C_COMPILER=$cc -DCMAKE_CXX_COMPILER=$cxx \
            "-DCMAKE_CXX_FLAGS=$flags" -DCMAKE_CXX_STANDARD=$std -DCMAKE_BUILD_TYPE=$type \
            -DCBRIDGE_TEST_EXCEPTIONS=$exceptions "-DCBRIDGE_SANITIZE=$sanitize" >"$log" 2>&1 &&
       cmake --build "$dir" --parallel "$JOBS" >>"$log" 2>&1 &&
       (cd "$dir" && $wrap ctest --output-on-failure -j "$JOBS") >>"$log" 2>&1
    then echo "pass $name: $(grep "tests passed" "$log")"
    else echo "FAIL $name: see $log"; exit 1
    fi
' matrix
