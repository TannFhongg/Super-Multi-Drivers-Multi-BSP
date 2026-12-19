# Claude instructions for this repository

These rules apply to every Claude session, including resumed work, reviews,
handoffs and delegated tasks in every phase.

- Read only the source sections assigned to you. Never survey or reread the
  entire codebase, even by splitting it into files or successive line ranges.
- Locate the assigned functions, symbols or tests by name within the assigned
  paths. Inspect only the relevant lines and directly required dependencies
  within that scope. Do not read a whole file just to find one function.
- Reuse prior findings. Check the diff first and read only changed sections.
- If progress requires code outside your assignment, report the exact symbol,
  missing information and reason to the coordinator for a scoped follow-up.
- Keep required builds, tests and independent reviews in place. A full test
  run does not require reading all of the source files it compiles.
