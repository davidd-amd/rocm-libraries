import os
import struct
import sys
import time
from collections import defaultdict

sys.path.insert(0, "/src/python/tests")

import origami
from helpers import HARDWARE, create_config_list, get_matrix_instructions
from test_ranking_regression import TEST_PROBLEM_SIZES, create_problem

DTYPE = "f16"
ARCHS = ["gfx942", "gfx950"]
SHAPE_IDX = [0, 1, 6, 8, 17, 28, 36, 11, 12, 13, 15, 23]
WGMS = [1, 4, 8, 2, 16, -4, 0]
GEMM = origami.model_t.gemm


def bits(x):
    return struct.pack("<d", x)


def make_cfg(mt, mi, occ, wgm):
    c = origami.config_t()
    c.mt = origami.dim3_t(*mt)
    c.mi = origami.dim3_t(*mi)
    c.occupancy = occ
    c.workgroup_mapping = wgm
    return c


def tile_key(cfg):
    return (cfg.mt.m, cfg.mt.n, cfg.mt.k, cfg.mi.m, cfg.mi.n, cfg.mi.k, cfg.occupancy)


def per_wgm_latencies(problem, hw, mt, mi, occ):
    rows = {}
    for w in WGMS:
        cfg = make_cfg(mt, mi, occ, w)
        r = origami.rank_configs(problem, hw, [cfg], GEMM)
        lat_rank = r[0].latency
        lat_direct = origami.compute_total_latency(problem, hw, cfg)
        rows[w] = (lat_rank, lat_direct, r[0].config.workgroup_mapping)
    return rows


def section_fixed_tile():
    print("== SECTION A: fixed tile, wgm sweep (each config ranked alone) ==")
    print(f"env ANALYTICAL/ORIGAMI vars: {[k for k in os.environ if 'ANALYTICAL' in k or 'ORIGAMI' in k]}")
    summary = []
    for arch in ARCHS:
        hw = HARDWARE[arch]
        rec = hw.get_recommended_matrix_instruction(origami.string_to_datatype(DTYPE))
        mi = (rec.m, rec.n, rec.k)
        mt = (128, 128, 64)
        occ = 1
        print(f"-- arch={arch} dtype={DTYPE} TN mt={mt} mi={mi} occ={occ} MIs={get_matrix_instructions(hw, DTYPE)}")
        for i in SHAPE_IDX:
            m, n, k, b = TEST_PROBLEM_SIZES[i]
            problem = create_problem(m, n, k, DTYPE, b)
            rows = per_wgm_latencies(problem, hw, mt, mi, occ)
            base = rows[1][0]
            same_rank = all(bits(v[0]) == bits(base) for v in rows.values())
            same_direct = all(bits(v[1]) == bits(rows[1][1]) for v in rows.values())
            wgm_echo = all(v[2] == w for w, v in rows.items())
            print(f"{arch} {m}x{n}x{k}x{b} identical_rank={same_rank} identical_direct={same_direct} wgm_echo_ok={wgm_echo}")
            for w in WGMS:
                print(f"    wgm={w:>3} rank_lat={rows[w][0]!r} direct_lat={rows[w][1]!r}")
            summary.append((arch, f"{m}x{n}x{k}x{b}", same_rank, same_direct))
    return summary


def full_rank(problem, hw, configs):
    t = time.time()
    ranked = origami.rank_configs(problem, hw, configs, GEMM)
    dt = time.time() - t
    groups = defaultdict(list)
    for pos, r in enumerate(ranked):
        groups[tile_key(r.config)].append((pos, r.config.workgroup_mapping, r.latency))
    nonident = []
    for key, members in groups.items():
        lats = {bits(l) for _, _, l in members}
        if len(lats) > 1:
            nonident.append((key, members))
    return ranked, groups, nonident, dt


def section_full_rank():
    print("== SECTION B: full regression candidate list, rank_configs ==")
    for arch in ARCHS:
        hw = HARDWARE[arch]
        for wgm_values in ([1, 4, 8], [8, 4, 1], [1, 2, 4, 8, 16, -4]):
            configs = create_config_list(
                hw, DTYPE,
                mt_sizes=[16, 32, 48, 96, 128, 192, 224, 256, 336, 448, 512],
                depth_unroll=[16, 32, 64, 128, 512, 1024],
                occupancy_values=[1, 2],
                wgm_values=wgm_values,
            )
            for i in (0, 12):
                m, n, k, b = TEST_PROBLEM_SIZES[i]
                problem = create_problem(m, n, k, DTYPE, b)
                ranked, groups, nonident, dt = full_rank(problem, hw, configs)
                win = tile_key(ranked[0].config)
                print(f"-- {arch} {m}x{n}x{k}x{b} input_wgm_order={wgm_values} n_cfg={len(configs)} rank_s={dt:.2f}")
                print(f"   top{len(wgm_values)+1}: " + "; ".join(
                    f"#{p} {tile_key(r.config)} wgm={r.config.workgroup_mapping} lat={r.latency!r}"
                    for p, r in enumerate(ranked[:len(wgm_values) + 1])))
                print(f"   winner tile {win} wgm variants: {groups[win]}")
                print(f"   tiles={len(groups)} tiles_with_nonidentical_wgm_latency={len(nonident)}")
                for key, members in nonident[:3]:
                    print(f"     COUNTEREXAMPLE {key}: {members}")


def section_sweep():
    print("== SECTION C: all 200 problems x 4 transposes, full list wgm=[1,4,8], per-tile bit-identity ==")
    T = origami.transpose_t
    for arch in ARCHS:
        hw = HARDWARE[arch]
        configs = create_config_list(
            hw, DTYPE,
            mt_sizes=[16, 32, 48, 96, 128, 192, 224, 256, 336, 448, 512],
            depth_unroll=[16, 32, 64, 128, 512, 1024],
            occupancy_values=[1, 2],
            wgm_values=[1, 4, 8],
        )
        n_rank = 0
        n_groups = 0
        n_nonident = 0
        n_rejected_groups = 0
        top3_wgm_only = 0
        partial_groups = 0
        baseline_mismatch = 0
        baseline_checked = 0
        examples = []
        from test_ranking_regression import load_baseline, result_to_config_tuple, TOP_K
        t0 = time.time()
        for ta in (T.T, T.N):
            for tb in (T.T, T.N):
                for (m, n, k, b) in TEST_PROBLEM_SIZES:
                    problem = create_problem(m, n, k, DTYPE, b, ta, tb)
                    try:
                        ranked, groups, nonident, _ = full_rank(problem, hw, configs)
                    except Exception as e:
                        print(f"   EXC {arch} {m}x{n}x{k}x{b}: {e}")
                        continue
                    n_rank += 1
                    n_groups += len(groups)
                    n_nonident += len(nonident)
                    n_rejected_groups += sum(
                        1 for g in groups.values() if g[0][2] >= sys.float_info.max)
                    t3 = [tile_key(r.config) for r in ranked[:3]]
                    w3 = [r.config.workgroup_mapping for r in ranked[:3]]
                    if len(set(t3)) == 1 and w3 == [1, 4, 8]:
                        top3_wgm_only += 1
                    partial_groups += sum(1 for g in groups.values() if len(g) != 3)
                    base = load_baseline(arch, DTYPE, ta, tb)
                    key = f"{m}x{n}x{k}x{b}"
                    if base is not None and key in base:
                        baseline_checked += 1
                        if [result_to_config_tuple(r) for r in ranked[:TOP_K]] != base[key]:
                            baseline_mismatch += 1
                    if nonident and len(examples) < 3:
                        examples.append((f"{m}x{n}x{k}x{b}", nonident[0]))
        print(f"-- {arch} f16 rank_calls={n_rank} tile_groups={n_groups} "
              f"groups_with_nonidentical_latency={n_nonident} rejected_groups(lat=DBL_MAX)={n_rejected_groups} "
              f"top3_same_tile_wgm_1_4_8={top3_wgm_only}/{n_rank} partial_wgm_groups={partial_groups} "
              f"baseline_top5_mismatch={baseline_mismatch}/{baseline_checked} elapsed_s={time.time()-t0:.1f}")
        for ex in examples:
            print(f"   COUNTEREXAMPLE {ex}")


if __name__ == "__main__":
    which = sys.argv[1] if len(sys.argv) > 1 else "AB"
    print(f"origami {origami.__version__} from {origami.__file__}")
    if "A" in which:
        s = section_fixed_tile()
        print("SUMMARY_A identical_rank_all=", all(x[2] for x in s), "identical_direct_all=", all(x[3] for x in s), "n=", len(s))
    if "B" in which:
        section_full_rank()
    if "C" in which:
        section_sweep()
