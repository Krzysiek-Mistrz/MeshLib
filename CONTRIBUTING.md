# Contributing 2 MeshLib

Bug reports, ideas & pull requests r welcome. New here? Look 4 issues labeled
[good first issue](https://github.com/Krzysiek-Mistrz/MeshLib/labels/good%20first%20issue).

## Reporting a bug

Open an [issue](https://github.com/Krzysiek-Mistrz/MeshLib/issues) w/:

- what u did, what u expected & what happened
- MCU or PC, compiler & lib version
- the smallest code that shows it

## Issue first

Every PR is tied 2 one issue, no issue -> no PR.

1. Find an [issue](https://github.com/Krzysiek-Mistrz/MeshLib/issues) or open a new one.
2. Wait 4 the maintainer 2 give it labels. An issue w/o labels is not open 4 work yet.
3. Comment that u take it, so 2 people dont do the same thing.

| Label | Meaning |
|---|---|
| `good first issue` | small, a good start |
| `help wanted` | anybody can take it |
| `bug` / `feature` | what kind of work it is |
| `C` / `C++` | language u need |

## Making a change

Fork & branch off `main`, the prefix says what it is -> `feature/`, `fix/`, `refactor/` or `docs/`:

```sh
git switch -c feature/short-name
```

Run the tests b4 u push:

```sh
sh tests/run.sh
# or w/ CMake
cmake -S . -B build -DMESH_BUILD_TESTS=ON
cmake --build build && ctest --test-dir build --output-on-failure
```

Tests live in `tests/`, plain C w/ a fake radio. A bug fix comes w/ a test that fails w/o it.

## Code rules

- C11, no dynamic memory
- The core in `src/` knows nothing about radios, no HAL, ESP-IDF or RTOS includes. The radio comes in through the callbacks of `mesh_config_t`.
- match the style around u, comments r short & explain why
- blank line between a declaration or assignment & the next `if` / `for` / `switch`, and after a closing `}`
- public API gets Doxygen comments w/ `@param` & `@return`, say units & ranges

## Pull requests

- 1 PR 4 1 labeled issue, PRs w/o one dont get reviewed
- title starts w/ `feat:`, `fix:`, `refactor:` or `docs:`
- description: `desc: ...` & `Closes #<number>`
- add a line under `[Unreleased]` in [CHANGELOG.md](CHANGELOG.md), versions follow Semantic Versioning
- update the README if the API changes
- say what u checked on hardware & what only builds or runs in host tests
- CI has 2 be green

## License

Contributions go under the repo [LICENSE](LICENSE), read it b4, it restricts selling & sublicensing.
