<!--
SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>

SPDX-License-Identifier: MPL-2.0
-->

# Security

## Report a problem

Please do not open a public issue. Use *Report a vulnerability* on the *Security* tab of the repository on GitHub, which is
only visible to the maintainers. Describe what an attacker controls, what happens, and the smallest input that shows it.

This is a small project without guaranteed response times. Only the latest version of the main branch is supported.

## What to expect from the tool

`csa-complexity` parses source code with Clang; it does not run it. Some of its input may come from others:

| input | trusted? |
|---|---|
| source files, and files that they include | no |
| a `compile_commands.json` or `compile_flags.txt` | no: only flags that affect parsing are passed on |
| the command line, including flags after `--` and `--trust-compile-flags` | yes: it is yours |

It is a security problem if untrusted input makes the tool run a program, load code, or write a file, or if it lets
forged entries into the JSON output.

It is a normal bug, for which a public issue is fine, if input makes the tool crash, hang, use too much memory, or give a
wrong result.

Clang is not hardened against malicious source code. Analyze code from an unknown origin in a container or virtual
machine, without access to your files or credentials. It can include any file that you can read, so do not publish the
output for unknown code unread.
