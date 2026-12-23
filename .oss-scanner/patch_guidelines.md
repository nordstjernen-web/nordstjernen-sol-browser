# How we would like patches made

- Against `main`, one fix per patch, and only what the fix needs: no
  refactoring and no reformatting.
- If the same mistake occurs in several places, fix all of them, preferably
  in one shared helper.
- No code comments. Each file has a single header comment and nothing more;
  use clear names instead.
- Follow the style of the surrounding code. The build must give no new
  warnings with GCC and Clang.
- Do not add tests, fixtures or test pages. The project has no automated
  test suite; describe in the commit message how the fix was checked.
- No special cases for particular sites or host names.
- Commit message: a short imperative subject, then the cause and the effect,
  then a trailer that names the bug in a few hyphenated words, for example
  `Security-Fix: css-grid-auto-repeat-overread`.
