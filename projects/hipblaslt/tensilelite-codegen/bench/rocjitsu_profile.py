# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT

"""Collect a single verified rocJitsu instruction mix and LDS bank dispatch."""

import json
import subprocess


def _reports(path, schema):
    records = [json.loads(line) for line in path.read_text().splitlines()]
    if any(record.get("schema") != schema for record in records):
        raise ValueError(f"Unexpected report schema in {path}")
    return records


def profile_dispatch(runner, config_path, output, target, image, symbol, *fixture, lds_banks=True):
    output.mkdir(parents=True)
    config = json.loads(config_path.read_text())
    config["vm"]["target"] = target
    config["plugins"] = {"instruction-mix": {}}
    if lds_banks:
        config["plugins"]["lds-banks"] = {}
    config["require_all_plugins"] = True
    config["sinks"] = {"types": ["file"], "dir": str(output)}
    config_file = output / "config.json"
    config_file.write_text(json.dumps(config, indent=2) + "\n")
    with (output / "replay.log").open("w") as log:
        subprocess.run([runner, config_file, image, symbol, *fixture],
                       stdout=log, stderr=subprocess.STDOUT, check=True)

    mix = _reports(output / "instruction-mix.log", "rocjitsu.instruction_mix.v1")
    if [record["record"] for record in mix] != ["dispatch", "summary"] or not mix[1]["complete"]:
        raise ValueError(f"{output} did not complete one instruction-mix dispatch")
    if not lds_banks:
        return mix[0], None
    banks = _reports(output / "lds-banks.log", "rocjitsu.lds_banks.v1")
    lds_dispatches = [record for record in banks if record["record"] == "dispatch"]
    if len(lds_dispatches) != 1 or not lds_dispatches[0]["complete"]:
        raise ValueError(f"{output} did not complete one LDS bank-analysis dispatch")
    dispatch, lds = mix[0], lds_dispatches[0]
    if (lds["workgroups"] != dispatch["workgroups"] or lds["dispatch_id"] != dispatch["dispatch_id"]
            or lds["issues"] != dispatch["families"]["lds"]["executions"]):
        raise ValueError(f"{output} reports disagree about the dispatch or its LDS instructions")
    return dispatch, lds
