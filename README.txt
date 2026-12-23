MUCK / FISSION Phase 1 ID compatibility files

Extract this archive directly into the MUCK repository root. It replaces:
  src/fission/FissionIds.h
  src/fission/FissionIds.cpp
  tests/general/test_fission_ids.cpp
and adds:
  src/fission/README.md

No CMake changes are included because the current MUCK working tree already
registers FissionIds.h/.cpp in gecko_core and test_fission_ids.cpp in
 general_tests.

After overlaying, from the MUCK repository root:
  git diff --check
  make -C build general_tests
  ./build/general_tests "[fission]"

The implementation follows the case-insensitive shared DJB2 base hash that
you have implemented and tested in FISSION. The exact identifier formulas,
normalization, fixed ranges, and non-DJB2 art/script algorithms are documented
in src/fission/README.md.
