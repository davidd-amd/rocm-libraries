# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
"""Executable design examples, not an Origami implementation or Python binding.

Costs are invented. Full model, profile, resource and backend validation is absent.
"""
import math


def checked_product(a, b):
    if a < 0 or b < 0 or a * b > 2**64 - 1:
        raise ValueError("element count overflow or negative input")
    return a * b


def rank_plans(plans, input_order, fraction=0.0):
    """Choose one plan per ID; apply the catalog's proposed anchored policy."""
    if not math.isfinite(fraction) or not 0 <= fraction <= 1:
        raise ValueError("fraction must be finite and in [0,1]")
    if len(input_order) != len(set(input_order)):
        raise ValueError("duplicate candidate ID")
    positions = {identity: position for position, identity in enumerate(input_order)}
    winners, rejected = {}, []
    for identity, plan_name, cost in plans:
        if identity not in positions:
            raise ValueError("unknown candidate ID")
        if not math.isfinite(cost) or cost < 0:
            rejected.append((identity, plan_name, "model_failure"))
            continue
        if identity not in winners or cost < winners[identity][2]:
            winners[identity] = (identity, plan_name, cost)
    ranked = sorted(winners.values(), key=lambda value: (value[2], positions[value[0]]))
    if ranked:
        best = ranked[0][2]
        prefix = [row for row in ranked if row[2] - best <= fraction * best]
        ranked = sorted(prefix, key=lambda row: positions[row[0]]) + ranked[len(prefix):]
    return ranked, rejected


def apply_matching_patches(base, rules):
    """All supplied rules already match; demonstrate presence and conflict rules."""
    if len({rule['id'] for rule in rules}) != len(rules):
        raise ValueError("duplicate rule ID")
    result, assigned, order = dict(base), set(), []
    for rule in sorted(rules, key=lambda rule: (rule['priority'], rule['id'].encode('utf-8'))):
        for field, value in rule['patch'].items():
            key = rule['priority'], field
            if key in assigned:
                raise ValueError("conflicting same-priority field: " + field)
            assigned.add(key)
            result[field] = value
        order.append(rule['id'])
    return result, order


def expect_error(operation):
    try:
        operation()
    except ValueError:
        return
    raise AssertionError("expected ValueError")


def main():
    expect_error(lambda: checked_product(2**63, 4))
    print("10 overflow: rejected before size arithmetic continues")
    plans = [(17, 'split1', 120.0), (17, 'split2', 95.0), (18, 'split1', 100.0)]
    ranked, _ = rank_plans(plans, [17, 18])
    assert ranked == [(17, 'split2', 95.0), (18, 'split1', 100.0)]
    print("13/28 best plan per ID:", ranked)
    ranked, rejected = rank_plans([(17, 'split1', math.nan)], [17])
    assert ranked == [] and rejected == [(17, 'split1', 'model_failure')]
    print("20/21 non-finite-only input: ranked=[], rejection retained")
    ranked, _ = rank_plans([('A', 'p', 101.0), ('B', 'p', 100.0), ('C', 'p', 103.0)],
                           ['A', 'B', 'C'], 0.01)
    assert [row[0] for row in ranked] == ['A', 'B', 'C']
    print("27 near-best order:", [row[0] for row in ranked])
    zeros, _ = rank_plans([('B', 'p', 0.0), ('A', 'p', 0.0), ('C', 'p', 0.1)],
                          ['A', 'B', 'C'], 1.0)
    assert [row[0] for row in zeros] == ['A', 'B', 'C']
    tied, _ = rank_plans([(17, 'first', 5.0), (17, 'second', 5.0)], [17])
    assert tied[0][1] == 'first'
    expect_error(lambda: rank_plans([], [], math.nan))
    expect_error(lambda: rank_plans([], [17, 17]))
    print("27 boundaries: zero scores, plan ties, invalid fraction and duplicate IDs checked")
    gflops = (2 * 10 * 10 * 10 * 4) / (1000 / 1e9) / 1e9
    assert math.isclose(gflops, 8.0)
    print("29 aggregate batch throughput:", gflops, "GFLOP/s")
    result, _ = apply_matching_patches({'weight': 2, 'tail': 700}, [
        {'id': 'tail', 'priority': 10, 'patch': {'tail': 10}}])
    assert result == {'weight': 2, 'tail': 10}
    print("31 sparse override:", result)
    unchanged, _ = apply_matching_patches({'tail': 700}, [])
    zero, _ = apply_matching_patches({'tail': 700}, [
        {'id': 'reset', 'priority': 10, 'patch': {'tail': 0}}])
    assert unchanged['tail'] == 700 and zero['tail'] == 0
    print("32 absent versus explicit zero:", unchanged, zero)
    expect_error(lambda: apply_matching_patches({}, [
        {'id': 'a', 'priority': 10, 'patch': {'weight': 1.2}},
        {'id': 'b', 'priority': 10, 'patch': {'weight': 1.4}}]))
    _, order = apply_matching_patches({}, [
        {'id': 'z', 'priority': 10, 'patch': {'tail': 10}},
        {'id': 'a', 'priority': 10, 'patch': {'weight': 1.2}}])
    assert order == ['a', 'z']
    print("33 conflicting fields rejected; disjoint rule order:", order)
    ratio, regret = 20 / 10, (20 - 10) / 10
    assert ratio == 2.0 and regret == 1.0
    print("43 illustrative selection ratio=2.0; regret=100%")


if __name__ == '__main__':
    main()
