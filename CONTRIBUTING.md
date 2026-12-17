# Contributing

Thanks for helping! Bug reports and ideas are welcome as
[issues](https://github.com/varnholt/kinetik/issues).

## Code

- Build: see the [README](README.md#build-it-yourself). Try changes with `examples/player`.
- Style: follow the code around you. Three-space indent, braces on their own lines,
  names that say what things do, one job per function, no magic numbers.
- Keep the editor simple. Kinetik is for artists: a new feature should feel obvious
  without reading a manual.
- Every pull request builds on Windows, Linux and macOS and runs the tests.

## Releases

Update [CHANGELOG.md](CHANGELOG.md) and the version in `CMakeLists.txt`, then push a
tag `v<version>`. GitHub builds the zips and publishes the release.
