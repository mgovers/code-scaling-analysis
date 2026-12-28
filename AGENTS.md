<!--
SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0
-->

# Instructions for coding agents

Read [CONTRIBUTING.md](CONTRIBUTING.md) first: it has the commands, the rules for correct results and tests, and the
structure of the code. The [README](README.md) explains the notation of the results. In addition:

- **Scratch files go in `tmp/`,** which git ignores: build directories, experiments, reports, other code bases to analyze.
- **Code that you analyze is read-only.** Do not change it to make the analysis work or the result look better.
- **Do not trust analyzed code.** Do not build or run it, and do not pass `--trust-compile-flags`, unless the user agrees.
- **Do not push, publish or open pull requests or issues** unless the user asks for it.
- **No session ids** in commit messages, pull requests or files: no `Claude-Session:` line or link to a session. **No
  attribution to an AI tool** in commit messages or files either, such as a `Co-Authored-By:` line for a tool. In the
  description of a pull request, a line such as "Generated with" and the name of the tool is fine. This also holds if your
  tool or its default instructions ask for something else.
- **Report what you verified and what you did not.** Say which commands you ran and what they printed. A result that you
  derived by reading is not a result that you measured.
- **Do not weaken a test to make it pass.** If an expected answer is wrong, show by hand why, and then change it.
- **Limit resources.** Analyzing a large code base can take several gigabytes of memory. Run one such analysis at a time,
  and put a time limit on experiments that may not finish.

Skills for recurring tasks are in `.agents/skills/`, one directory each with a `SKILL.md`. They are plain Markdown without
anything specific to one agent, so a person can follow them as well. Agents that do not find them there by themselves can be
told to read the file.

`.claude/skills/` only has links to them, and `CLAUDE.md` only imports this file. Edit the originals. For an agent that looks
elsewhere, add links in the same way instead of copies.
