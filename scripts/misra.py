#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-3-Clause
"""Check drivers/ against the MISRA C rules of spec/misra/rules.yaml.

Cppcheck (addon misra.py), GCC and Clang do most of the work. The functions check_*() cover rules
where the addon is less strict than the rule. The exit status is 1 when a finding is left.
"""

import argparse
import errno
import fnmatch
import os
import re
import shutil
import subprocess
import sys
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

try:
    import yaml
except ImportError:
    sys.exit("misra.py needs PyYAML (package python3-yaml)")

ROOT = Path(__file__).resolve().parent.parent
RULES = ROOT / "spec/misra/rules.yaml"

# Two builds that together contain all lines: registers of a board, and access functions of the user
CONFIGS = (("CONFIG_NODE_NAMES", "CONFIG_MMIO_READBACK", "CONFIG_TRACE"), ("CONFIG_MMIO_ACCESSORS",))

# Rules about unused things. For a file that several chips share, each of them has to report them.
UNUSED = {"2.3", "2.4", "2.5", "8.7"}

KEYWORDS = {"if", "for", "while", "switch", "return", "sizeof", "defined"}


class Finding(tuple):
    """(rule, file, line, message)"""

    def __new__(cls, rule, file, line, message=""):
        return super().__new__(cls, (rule, str(file), int(line), message))


def chips():
    return sorted(p.parent.parent.name for p in ROOT.glob("drivers/ckc/*/include/ckc_node.h"))


def driver_dirs(chip):
    """Directories of the driver for a chip: its own, those of its models, then common/"""
    top = ROOT / "drivers/ckc"
    models = top / chip / "models"
    names = ["include", *models.read_text().split()] if models.is_file() else []
    return [*(d for d in sorted((top / chip).rglob("*")) if d.is_dir()),
            *(top / "model" / n for n in names),
            *(top / "common" / t for t in ("include", "core", "composite", "node", "mmio", "trace"))]


def sources(chip):
    """C files of a chip; one of the chip takes the place of one in common/ with the same name"""
    found = {}
    for path in driver_dirs(chip):
        for file in sorted(path.glob("*.c")):
            found.setdefault(file.name, file)
    return [str(f.relative_to(ROOT)) for f in found.values()]


def files_of(chip):
    """The sources of a chip and the headers they reach"""
    headers = {}
    for path in driver_dirs(chip):
        for header in path.glob("*.h"):
            headers.setdefault(header.name, []).append(str(header.relative_to(ROOT)))
    names = set()
    queue = list(sources(chip))
    while queue:
        name = queue.pop()
        if name in names:
            continue
        names.add(name)
        for header in re.findall(r'#include "([^"]+)"', (ROOT / name).read_text()):
            queue += headers.get(header, [])
    return sorted(names)


def flags_of(chip, config):
    dirs = ["include"] + [str(d.relative_to(ROOT)) for d in driver_dirs(chip)]
    return ["-I" + d for d in dirs] + ["-D" + c for c in config]


def tool_list(rules, tool):
    """All messages or warnings that the rules want from a tool: {name: rule}"""
    found = {}
    for number, rule in rules.items():
        check = rule["check"]
        for name in check.get(tool, []) if isinstance(check, dict) else []:
            found.setdefault(name, number)
    return found


def run(command):
    return subprocess.run(command, cwd=ROOT, capture_output=True, text=True, check=False)


# Tools


def run_cppcheck(tool, chip, config, messages):
    text = "".join((ROOT / f).read_text() for f in files_of(chip))
    # Cppcheck does not read the headers of the system
    codes = [f"-D{e}={getattr(errno, e)}" for e in sorted(set(re.findall(r"\bE[A-Z]{3,}\b", text)))
             if hasattr(errno, e)]
    command = [tool, "--quiet", "--std=c99", "--platform=unix32", "--enable=style,warning",
               "--inconclusive", "--addon=misra", "--suppress=missingIncludeSystem",
               "--template={file}:{line}:{severity}:{id}:{message}",
               *flags_of(chip, config), *codes, *sources(chip)]
    result = run(command)
    found = set()
    for line in (result.stdout + result.stderr).splitlines():
        match = re.match(r"(.+?):(\d+):(\w+):([^:]+):(.*)", line)
        if not match:
            if line.strip():
                found.add(Finding("tool", "cppcheck", 0, line))
            continue
        file, number, severity, name, message = match.groups()
        if name.startswith("misra-c2012-"):
            found.add(Finding(name[len("misra-c2012-"):], file, number))
        elif name == "misra-config":
            found.add(Finding("tool", file, number, message))
        elif name in messages:
            found.add(Finding(messages[name], file, number, message))
        elif severity == "error":
            found.add(Finding("1.3", file, number, f"{name}: {message}"))
    # The write function cannot fail without CONFIG_MMIO_READBACK, but the callers do not know.
    if "CONFIG_MMIO_READBACK" not in config:
        found = {f for f in found if f[0] != "14.3"}
    return found


def run_compiler(tool, chip, config, warnings):
    """The compiler tells the warning, and with it the rule."""
    flags = ["-std=c99", "-pedantic-errors", "-O2", "-Wall", "-Wextra"]
    flags += [w for w in warnings if w.startswith("-W")]
    found = set()
    for source in sources(chip):
        result = run([tool, *flags, *flags_of(chip, config), "-c", source, "-o", os.devnull])
        for line in result.stderr.splitlines():
            match = re.match(r"(.+?):(\d+):\d+: (?:warning|(?:fatal )?error): (.*)", line)
            if match:
                file, number, message = match.groups()
                name = re.search(r"\[(-W[^\],=]+)", message)
                names = [w for w in warnings if name and w.split("=")[0] == name.group(1)]
                rule = warnings[names[0]] if names else "D2.1"
                found.add(Finding(rule, os.path.normpath(file), number, f"{tool}: {message}"))
        if result.returncode and not found:
            found.add(Finding("tool", source, 0, result.stderr.strip()))
    return found


# Checks of this script


def strip_comments(text):
    """The code without comments and strings; line numbers stay."""
    def blank(match):
        return re.sub(r"[^\n]", " ", match.group())
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\\n])*"', blank, text, flags=re.S)


def line_of(text, pos):
    return text.count("\n", 0, pos) + 1


def functions(code):
    """{name: body} of the functions; the code has the opening brace of a function in column 0."""
    pattern = r"^[a-z][^;{}#=]*?\b(\w+)\([^;{}]*?\)\n\{\n(.*?)^\}"
    return {m.group(1): m for m in re.finditer(pattern, code, flags=re.S | re.M)}


def register_functions(codes):
    """Names of the functions that access a register, directly or not"""
    calls = {}
    for code in codes.values():
        for name, match in functions(code).items():
            called = set(re.findall(r"\b(\w+)\(", match.group(2))) - KEYWORDS
            calls.setdefault(name, set()).update(called)
    found = {n for n in calls if re.search(r"_mmio_(bus_)?(read|write)32$", n)}
    while True:
        more = {n for n, c in calls.items() if c & found} - found
        if not more:
            return found
        found |= more


def right_operand(code, pos):
    """Text behind && or ||, up to the end of the operand"""
    depth = 0
    for end in range(pos, len(code)):
        char = code[end]
        if char in "([{":
            depth += 1
        elif char in ")]}":
            depth -= 1
            if depth < 0:
                return code[pos:end]
        elif depth == 0 and (char in ";,?:" or code[end:end + 2] in ("&&", "||")):
            return code[pos:end]
    return code[pos:]


def check_text(file, code, allowed):
    for match in re.finditer(r"^\s*#\s*include\s*<([^>]+)>", code, flags=re.M):
        if match.group(1) not in allowed:
            yield Finding("21.x", file, line_of(code, match.start(1)), "header " + match.group(1))
    if file.endswith(".h"):
        guard = re.match(r"\s*#ifndef (\w+)\n#define (\w+)\n.*#endif\s*$", code, flags=re.S)
        if not guard or guard.group(1) != guard.group(2):
            yield Finding("D4.10", file, 1, "no include guard")
    patterns = (
        ("D4.6", r"\b(int|long|short|unsigned|signed)\b"),
        ("D4.15", r"\b(float|double)\b"),
        ("D4.9", r"^#define \w+\("),
        ("1.2", r"__\w+__\s+volatile|__attribute__|\btypeof\b"),
        ("10.5", r"\(enum \w+\)"),
        ("7.5", r"\bU?INT(8|16|32|64|MAX)_C\b"),
        ("22.8", r"\berrno\b(?!\.h)"),
    )
    for rule, pattern in patterns:
        for match in re.finditer(pattern, code, flags=re.M):
            yield Finding(rule, file, line_of(code, match.start()), match.group().strip())


def check_switch(file, code):
    """16.3: misra.py takes return for break."""
    for match in re.finditer(r"\breturn\b[^;]*;\s*(?=(case\b[^\n]*|default\s*):|\})", code):
        if match.group(1):
            yield Finding("16.3", file, line_of(code, match.start()), "clause ends with return")
        elif re.match(r"\s*\}", code[match.end():]):
            before = code[:match.start()]
            depth, pos = 0, len(before) - 1
            while pos >= 0 and depth >= 0:
                depth += {"}": 1, "{": -1}.get(before[pos], 0)
                pos -= 1
            if re.search(r"\bswitch\s*\([^\n]*\)\s*$", before[:pos + 1]):
                yield Finding("16.3", file, line_of(code, match.start()), "clause ends with return")


def check_exits(file, code):
    """15.4 and 15.5; the first one counts continue as well, which misra.py and the rule do not."""
    for match in functions(code).values():
        body, start = match.group(2), match.start(2)
        returns = [m.start() for m in re.finditer(r"\breturn\b", body)]
        for pos in returns[:-1]:
            yield Finding("15.5", file, line_of(code, start + pos), "more than one return")
        if returns and not re.fullmatch(r"return\b[^;]*;\s*", body[returns[-1]:]):
            yield Finding("15.5", file, line_of(code, start + returns[-1]), "return before the end")

        blocks, kind, depth = [], "", 0    # blocks: [kind, exits] of the open braces
        for token in re.finditer(r"\b(?:for|while|do|switch|break|continue)\b|[(){};]", body):
            text = token.group()
            if text in ("break", "continue"):
                kinds = ("loop", "switch") if text == "break" else ("loop",)
                block = next(b for b in reversed(blocks) if b[0] in kinds)
                block[1] += 1
                if block[0] == "loop" and block[1] > 1:
                    yield Finding("15.4", file, line_of(code, start + token.start()),
                                  "more than one break or continue in a loop")
            elif text in "()":
                depth += 1 if text == "(" else -1
            elif text == "{":
                blocks.append([kind, 0])
                kind = ""
            elif text == "}":
                blocks.pop()
            elif text != ";":
                kind = "switch" if text == "switch" else "loop"
            elif depth == 0:
                kind = ""


def check_side_effects(file, code, registers):
    """13.5: a register is volatile."""
    for match in re.finditer(r"&&|\|\|", code):
        used = set(re.findall(r"\b(\w+)\(", right_operand(code, match.end()))) & registers
        if used:
            yield Finding("13.5", file, line_of(code, match.start()),
                          "register access in " + min(used))


def check_tags(codes):
    """5.7: a tag has the name of nothing else."""
    tags = {}
    for file, code in codes.items():
        for match in re.finditer(r"\b(?:struct|union|enum) (\w+) \{", code):
            tags.setdefault(match.group(1), []).append((file, line_of(code, match.start())))
    for tag, places in tags.items():
        for place in places[1:]:
            yield Finding("5.7", *place, "tag used twice: " + tag)
        for file, code in codes.items():
            for match in re.finditer(rf"(?<!struct )(?<!union )(?<!enum )\b{tag}\b", code):
                yield Finding("5.7", file, line_of(code, match.start()), "name of a tag: " + tag)


def run_script(chip, allowed):
    names = files_of(chip) + ["include/ckc.h", "include/rst.h"]
    # keep the names of the headers, which are strings to strip_comments()
    codes = {f: strip_comments((ROOT / f).read_text()) for f in names}
    registers = register_functions(codes)
    found = set(check_tags(codes))
    for file, code in codes.items():
        found.update(check_text(file, code, allowed))
        found.update(check_switch(file, code))
        found.update(check_exits(file, code))
        found.update(check_side_effects(file, code, registers))
    return found


# Results


def source_line(file, line, cache={}):
    """The line, with the ones that continue it"""
    if file not in cache:
        path = ROOT / file
        cache[file] = path.read_text().splitlines() if path.is_file() else []
    lines = cache[file]
    return lines[line - 1] if 0 < line <= len(lines) else ""


def is_interface(finding):
    """Used outside of drivers/: a public function, or a definition in a public header"""
    rule, file, line, _ = finding
    if rule == "8.7":
        names = re.findall(r"\b(\w+)\(", source_line(file, line))
        headers = [*ROOT.glob("include/*.h"), *ROOT.glob("drivers/*/*/include/*.h")]
        public = "".join(h.read_text() for h in headers)
        return bool(names) and re.search(rf"\b{names[0]}\(", public) is not None
    return rule in UNUSED and (file.startswith("include/") or "/include/" in file)


def is_everywhere(finding, results):
    """Shared code is unused only when no chip uses it, which takes the results of all chips."""
    if set(results) != set(chips()):
        return False
    users = [r for c, r in results.items() if finding[1] in files_of(c)]
    return all(any(f[:3] == finding[:3] for f in r) for r in users)


def find_exception(finding, rules):
    rule, file, line, _ = finding
    text = source_line(file, line)
    for group in ("deviations", "false_positives"):
        for name, entry in rules[group].items():
            if rule in entry["rules"] and re.search(entry["code"], text) and \
                    any(fnmatch.fnmatch(file, f) for f in entry.get("files", ["*"])):
                return name
    return None


def category(rule, rules):
    group = rules["directives"] if rule.startswith("D") else rules["rules"]
    return group.get(rule.lstrip("D"), {"category": "required"})["category"]


def main():
    parser = argparse.ArgumentParser(description="Check drivers/ against spec/misra/rules.yaml")
    parser.add_argument("chips", nargs="*", type=str.lower,
                        help="default: all of " + ", ".join(chips()))
    parser.add_argument("--cppcheck", default=os.environ.get("CPPCHECK", "cppcheck"))
    parser.add_argument("--gcc", default=os.environ.get("GCC", "gcc"))
    parser.add_argument("--clang", default=os.environ.get("CLANG", "clang"))
    parser.add_argument("-j", "--jobs", type=int, default=4)
    parser.add_argument("-v", "--verbose", action="store_true",
                        help="show the accepted findings too")
    args = parser.parse_args()

    names = args.chips or chips()
    unknown = set(names) - set(chips())
    if unknown:
        parser.error("no such chip: " + ", ".join(sorted(unknown)))
    for tool in (args.cppcheck, args.gcc):
        if not shutil.which(tool):
            sys.exit(f"misra.py needs {tool}")

    rules = yaml.safe_load(RULES.read_text())
    every = {**{"D" + k: v for k, v in rules["directives"].items()}, **rules["rules"]}
    results = {chip: set() for chip in names}
    with ThreadPoolExecutor(args.jobs) as pool:
        jobs = [(c, pool.submit(run_script, c, rules["allowed_headers"])) for c in names]
        for chip in names:
            for config in CONFIGS:
                jobs.append((chip, pool.submit(run_cppcheck, args.cppcheck, chip, config,
                                               tool_list(every, "cppcheck"))))
                jobs.append((chip, pool.submit(run_compiler, args.gcc, chip, config,
                                               tool_list(every, "gcc"))))
                if shutil.which(args.clang):
                    jobs.append((chip, pool.submit(run_compiler, args.clang, chip, config,
                                                   tool_list(every, "clang"))))
        for chip, job in jobs:
            results[chip] |= job.result()

    left, accepted = set(), Counter()
    for chip, found in results.items():
        for finding in found:
            if finding[0] in UNUSED:
                if is_interface(finding):
                    continue
                if f"/{chip}/" not in finding[1] and not is_everywhere(finding, results):
                    continue
            name = find_exception(finding, rules)
            if name:
                accepted[name, finding[0]] += 1
                if args.verbose:
                    print(f"{finding[1]}:{finding[2]}: {finding[0]} accepted: {name}")
            else:
                left.add(finding)

    for rule, file, line, message in sorted(left, key=lambda f: (f[1], f[2], f[0])):
        text = message or source_line(file, line).strip()
        print(f"{file}:{line}: {rule} ({category(rule, rules)}) {text}")

    version = run([args.cppcheck, "--version"]).stdout.strip()
    print(f"\n{version}; chips: {', '.join(names)}")
    print("accepted: " + ", ".join(f"{n} {r} x{c}" for (n, r), c in sorted(accepted.items())))
    unused = [n for n in rules["deviations"] if n not in {k[0] for k in accepted}]
    if unused and not args.chips:
        print("deviations without a finding: " + ", ".join(unused))
    counts = Counter(category(f[0], rules) for f in left)
    print(f"left: {len(left)}" + "".join(f", {k} {v}" for k, v in sorted(counts.items())))
    return 1 if left else 0


if __name__ == "__main__":
    sys.exit(main())
