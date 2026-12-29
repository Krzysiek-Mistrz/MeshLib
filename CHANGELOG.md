# Changelog

All notable changes of MeshLib, format after [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
versions follow [Semantic Versioning](https://semver.org/): MAJOR breaks the API, MINOR adds features, PATCH fixes bugs.

## [Unreleased]

### Added
- GitHub Actions CI: host tests w/ ASan + UBSan, CMake + CTest, gcc static analyzer, Doxygen build
- Doxyfile, `mkdir -p build/doxygen && doxygen Doxyfile` builds the API docs into `build/doxygen/html`
- release workflow, pushing a tag `vX.Y.Z` creates a GitHub release
- CONTRIBUTING.md & a link 2 it in the README
