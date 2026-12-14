# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Run the CTest unit selections and check added executable library lines."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
from xml.etree import ElementTree


SOURCE = Path(__file__).resolve().parent
UNIT_TAG = "[isolated-unit]"
INTEGRATION_TAG = "[integration]"
UNIT_SELECTION = f"{UNIT_TAG}~{INTEGRATION_TAG}"
INTEGRATION_SELECTION = f"{INTEGRATION_TAG}~{UNIT_TAG}"
CPP_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx",
                ".inc", ".inl", ".ipp", ".tpp", ".cu", ".cuh", ".hip"}
HUNK = re.compile(r"^@@ -\d+(?:,\d+)? \+(\d+)(?:,(\d+))? @@", re.MULTILINE)


def output(command, **kwargs):
    process = subprocess.run(command, capture_output=True, text=True, **kwargs)
    if process.returncode:
        message = process.stderr.strip() or process.stdout.strip()
        raise ValueError(f"{command[0]} failed ({process.returncode}): {message}")
    return process.stdout


def source_roles(build):
    roles = {}
    for row in (build / "coverage-source-roles.tsv").read_text().splitlines():
        role, name = row.split("\t")
        if role not in {"application", "test-support"} or name in roles:
            raise ValueError(f"Invalid or duplicate CMake source role: {row}")
        roles[name] = role
    return roles


def source_fingerprint():
    files = output(["git", "-C", SOURCE, "ls-files", "--cached", "--others",
                    "--exclude-standard", "-z", "--", "."]).split("\0")
    manifest = hashlib.sha256()
    for name in sorted(set(files) - {""}):
        path = SOURCE / name
        if path.is_file():
            manifest.update(os.fsencode(name) + b"\0")
            manifest.update(hashlib.sha256(path.read_bytes()).digest())
    return manifest.hexdigest()


def changed_lines(base):
    repo = Path(output(["git", "-C", SOURCE, "rev-parse", "--show-toplevel"]).strip())

    def git(*command):
        return output(["git", "-C", repo, *command])

    base = git("rev-parse", "--verify", "--end-of-options", base + "^{commit}").strip()
    codegen = SOURCE.relative_to(repo)
    diff = ("diff", "--no-renames", "--no-ext-diff", "--no-textconv")
    tracked = set(git(*diff, "--diff-filter=ACMT", "--name-only", "-z", base, "--", codegen).split("\0"))
    untracked = set(git("ls-files", "--others", "--exclude-standard", "-z", "--", codegen).split("\0"))
    files = {}
    for name in sorted(tracked | untracked):
        if not name:
            continue
        path = (repo / name).relative_to(SOURCE)
        if path.suffix.lower() not in CPP_SUFFIXES:
            continue
        if name in untracked:
            added = list(range(1, len((SOURCE / path).read_text().splitlines()) + 1))
        else:
            patch = git(*diff, "--unified=0", base, "--", name)
            added = []
            for first, size in HUNK.findall(patch):
                added.extend(range(int(first), int(first) + int(size or 1)))
        if added:
            files[path.as_posix()] = added
    return base, git("rev-parse", "HEAD").strip(), files


def run_units(ctest, build, inventory, profiles):
    tests = json.loads(output([ctest, "--test-dir", build, "--show-only=json-v1",
                               "-FA", ".*"]))["tests"]
    integration = set()
    units = {}
    for test in tests:
        props = {item["name"]: item["value"] for item in test.get("properties", [])}
        labels = set(props.get("LABELS", []))
        command = test.get("command", [])
        name = test["name"]
        if "unit" in labels:
            if ("catch2" not in labels or "integration" in labels
                    or len(command) != 2 or command[1] != UNIT_SELECTION
                    or any(props.get(prop) for prop in ("DISABLED", "FIXTURES_REQUIRED",
                           "FIXTURES_SETUP", "FIXTURES_CLEANUP"))):
                raise ValueError(f"Invalid CTest unit registration: {name}")
            units[name] = (command, props.get("WORKING_DIRECTORY", build))
        elif "catch2" in labels:
            if "integration" not in labels or len(command) != 2 or command[1] != INTEGRATION_SELECTION:
                raise ValueError(f"Invalid CTest integration registration: {name}")
            integration.add(command[0])
    if not units:
        raise ValueError("CTest found no registered isolated Catch2 unit selections")

    strip = str(len(build.parts) - 1)
    cases = {}
    for name, (command, cwd) in units.items():

        def report(profile, selection, *args):
            env = {**os.environ, "GCOV_PREFIX": str(profile), "GCOV_PREFIX_STRIP": strip,
                   "GCOV_EXIT_AT_ERROR": "1"}
            return ElementTree.fromstring(output(
                [command[0], selection, "--reporter", "xml", *args], cwd=cwd, env=env,
            ))

        suite = report(inventory, "*", "--list-tests").findall("TestCase")
        classified = {UNIT_TAG: [], INTEGRATION_TAG: []}
        for case in suite:
            tags = case.findtext("Tags") or ""
            matching = [tag for tag in classified if tag in tags]
            if len(matching) != 1:
                raise ValueError(f"{name}: {case.findtext('Name')} requires exactly one test category tag")
            classified[matching[0]].append(case.findtext("Name"))
        if bool(classified[INTEGRATION_TAG]) != (command[0] in integration):
            raise ValueError(f"{name}: composition cases and CTest registration disagree")
        listed = sorted(classified[UNIT_TAG])
        if not listed:
            raise ValueError(f"{name}: CTest registered a unit suite with no isolated cases")
        selected = report(inventory, command[1], "--list-tests").findall("TestCase")
        if sorted(node.findtext("Name") for node in selected) != listed:
            raise ValueError(f"{name}: Catch2 unit filter did not select the isolated inventory")
        results = report(profiles, command[1]).findall("TestCase")
        passed = sorted(case.attrib["name"] for case in results
                        if case.find("OverallResult").attrib["success"] == "true")
        if listed != passed or len(results) != len(listed):
            raise ValueError(f"Catch2 selection did not run and pass the listed cases for {name}")
        cases[name] = passed
    if not cases or not any(profiles.rglob("*.gcda")):
        raise ValueError("No isolated Catch2 cases produced coverage data")
    return cases


def coverage_notes(build):
    database = build / "compile_commands.json"
    if not database.is_file():
        raise ValueError("Coverage requires a compile database from CMake with Ninja or Makefiles")
    notes = {}
    for entry in json.loads(database.read_text()):
        obj = entry.get("output")
        if not obj:
            # Older CMake versions omit the output field.
            command = shlex.split(entry["command"])
            obj = command[command.index("-o") + 1]
        note = (Path(entry["directory"]) / obj).with_suffix(".gcno").resolve()
        if not note.is_relative_to(build) or not note.is_file():
            raise ValueError(f"Missing GCC coverage notes at {note}; rebuild the coverage build")
        notes[note] = (Path(entry["directory"]) / entry["file"]).resolve()
    if not notes:
        raise ValueError("The current build contains no GCC coverage notes")
    return notes


def covered_lines(build, profiles, gcov, jobs, roles):
    notes = coverage_notes(build)
    unit_sources = {
        SOURCE / name for name in (build / "coverage-unit-profile-sources.txt").read_text().splitlines()
    }
    allowed = {note.relative_to(build).with_suffix(".gcda") for note, source in notes.items()
               if source in unit_sources}
    written = {path.relative_to(profiles) for path in profiles.rglob("*.gcda")}
    if unexpected := written - allowed:
        raise ValueError("Unit run wrote profiles outside the registered unit targets: "
                         + ", ".join(map(str, sorted(unexpected))))

    mirrors = []
    for note in sorted(notes):
        mirror = profiles / note.relative_to(build)
        mirror.parent.mkdir(parents=True, exist_ok=True)
        mirror.symlink_to(note)
        mirrors.append(mirror)
    seen, hit = {}, {}

    def counters(note):
        return json.loads(output([gcov, "-j", "-t", note]))["files"]

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        for files in pool.map(counters, mirrors):
            for file in files:
                path = Path(file["file"])
                if not path.is_relative_to(SOURCE):
                    continue
                path = path.relative_to(SOURCE)
                label = path.as_posix()
                if roles.get(label) == "application":
                    if executed := next((line["line_number"] for line in file["lines"] if line["count"]), None):
                        raise ValueError(f"An isolated unit executed application code: {label}:{executed}")
                if label in roles or path.suffix.lower() not in CPP_SUFFIXES:
                    continue
                for line in file["lines"]:
                    seen.setdefault(label, set()).add(line["line_number"])
                    if line["count"]:
                        hit.setdefault(label, set()).add(line["line_number"])
    if not hit:
        raise ValueError("Coverage profiles have no hits in production C++ source")
    return seen, hit


def check_files(added, seen, hit, reviewed):
    files, unresolved = {}, 0
    for path, lines in added.items():
        raw = (SOURCE / path).read_bytes()
        text = raw.decode("utf-8").splitlines()
        digest = hashlib.sha256(raw).hexdigest()
        missing = sorted(set(lines) & (seen.get(path, set()) - hit.get(path, set())))
        covered = sorted(set(lines) & hit.get(path, set()))
        unmapped = sorted(set(lines) - seen.get(path, set()))
        # Omitted template bodies can contain real behavior. Keep the individual
        # lines visible for review, even when GCC mapped other lines in the file.
        unmapped_review = [line for line in unmapped if needs_counter_review(text[line - 1])]
        accepted = []
        pending = []
        for line in sorted(missing + unmapped_review):
            entry = reviewed.pop((path, line), None)
            if entry is not None:
                if entry["expected"] != text[line - 1]:
                    raise ValueError(f"Stale coverage exception: {path}:{line}")
                if line in missing and entry["kind"] == "non-executable":
                    raise ValueError(f"GCC mapped the allegedly non-executable line: {path}:{line}")
                accepted.append(entry)
            else:
                pending.append(line)
        files[path] = {"sha256": digest, "hit": covered, "missed": missing,
                       "unmapped": unmapped, "unmapped_review": unmapped_review,
                       "unresolved": pending, "exceptions": accepted}
        unresolved += len(pending)
        if pending:
            print(f"{path}: {len(set(pending) & set(missing))} missed; "
                  f"{len(set(pending) & set(unmapped_review))} unmapped lines to review")
    if reviewed:
        raise ValueError(f"Coverage exceptions no longer match the diff: {', '.join(f'{path}:{line}' for path, line in reviewed)}")
    return files, unresolved


def needs_counter_review(source):
    line = source.partition("//")[0].strip()
    return bool(line and line not in {"{", "}", "};", "public:", "private:", "protected:"}
                and not line.startswith(("#include ", "#pragma ", "namespace ", "using ")))


def read_exceptions(path):
    result = {}
    if path:
        for entry in json.loads(path.read_text()):
            filename, line = entry["path"], entry["line"]
            if (type(line) is not int or line < 1 or (filename, line) in result
                    or entry.get("kind") not in {"unreachable", "fault-injection", "compiler", "non-executable"}
                    or not entry["reason"].strip() or not entry["evidence"].strip()):
                raise ValueError(f"Coverage exception needs an allowed kind, unique line, reason and evidence: {filename}:{line}")
            result[(filename, line)] = entry
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", required=True, type=Path)
    parser.add_argument("--base", required=True, help="Commit immediately before the ticket")
    parser.add_argument("--gcov", default="gcov", help="gcov from the GCC used to build")
    parser.add_argument("--exceptions", type=Path, help="Reviewed exceptions for this ticket")
    parser.add_argument("--report", type=Path, help="Default: added-unit-coverage.json in the build directory")
    parser.add_argument("-j", "--jobs", type=int, default=8)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    build = args.build_dir.resolve()
    try:
        reviewed = read_exceptions(args.exceptions)
        source_sha256 = source_fingerprint()
        cache = dict(line.split("=", 1) for line in (build / "CMakeCache.txt").read_text().splitlines()
                     if "=" in line and not line.startswith(("#", "//")))
        if (cache.get("TL_ENABLE_UNIT_COVERAGE:BOOL") != "ON"
                or cache.get("CMAKE_HOME_DIRECTORY:INTERNAL") != str(SOURCE)):
            raise ValueError("Configure this source tree with -DTL_ENABLE_UNIT_COVERAGE=ON first")
        subprocess.run([cache["CMAKE_COMMAND:INTERNAL"], "--build", build, "--parallel", str(args.jobs)],
                       check=True)
        base, head, added = changed_lines(args.base)
        roles = source_roles(build)
        outside_library = {name: {"role": roles[name], "added_lines": lines}
                           for name, lines in added.items() if name in roles}
        added = {name: lines for name, lines in added.items() if name not in roles}
        with tempfile.TemporaryDirectory(prefix="codegen-unit-coverage-") as scratch:
            inventory, profiles = (Path(scratch) / group for group in ("discovery", "units"))
            cases = run_units(cache["CMAKE_CTEST_COMMAND:INTERNAL"], build, inventory, profiles)
            seen, hit = covered_lines(build, profiles, args.gcov, args.jobs, roles)
        files, unresolved = check_files(added, seen, hit, reviewed)
        if source_fingerprint() != source_sha256:
            raise ValueError("Codegen source changed during coverage measurement; run the check again")
        report = {"schema_version": 2, "base": base, "head": head, "isolated_cases": cases,
                  "codegen_source_sha256": source_sha256,
                  "files": files, "outside_library": outside_library,
                  "unresolved": unresolved}
        target = args.report or build / "added-unit-coverage.json"
        target.write_text(json.dumps(report, indent=2) + "\n")
        covered = sum(len(info["hit"]) for info in files.values())
        missed = sum(len(info["missed"]) for info in files.values())
        print(f"{sum(map(len, cases.values()))} isolated Catch2 cases passed; "
              f"{covered}/{covered + missed} added library lines with GCC counters were reached; "
              f"{unresolved} unresolved coverage items. Report: {target}")
        return bool(unresolved)
    except (OSError, ValueError, KeyError, TypeError, ElementTree.ParseError, subprocess.CalledProcessError) as error:
        parser.exit(2, f"{error}\n")


if __name__ == "__main__":
    raise SystemExit(main())
