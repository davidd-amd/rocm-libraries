.amdgcn_target "amdgcn-amd-amdhsa--gfx950"
.text
.globl native_mfma_batched_probe_not_k0
.p2align 8
.type native_mfma_batched_probe_not_k0,@function
native_mfma_batched_probe_not_k0:
  s_load_dword s20, s[0:1], 16
  s_load_dword s21, s[0:1], 20
  s_load_dword s23, s[0:1], 24
  s_load_dword s22, s[0:1], 28
  s_load_dwordx2 s[24:25], s[0:1], 32
  s_load_dwordx2 s[26:27], s[0:1], 40
  s_load_dword s28, s[0:1], 48
  s_load_dword s29, s[0:1], 56
  s_load_dword s30, s[0:1], 64
  s_load_dword s31, s[0:1], 68
  s_load_dwordx2 s[32:33], s[0:1], 72
  s_load_dwordx2 s[34:35], s[0:1], 80
  s_load_dword s36, s[0:1], 88
  s_load_dword s37, s[0:1], 96
  s_load_dwordx2 s[38:39], s[0:1], 104
  s_load_dwordx2 s[40:41], s[0:1], 112
  s_load_dword s42, s[0:1], 120
  s_load_dword s43, s[0:1], 124
  s_load_dword s44, s[0:1], 128
  s_load_dword s45, s[0:1], 132
  s_load_dword s46, s[0:1], 136
  s_load_dword s48, s[0:1], 52
  s_load_dword s49, s[0:1], 60
  s_load_dword s50, s[0:1], 92
  s_load_dword s51, s[0:1], 100
  s_load_dword s52, s[0:1], 0
  s_load_dword s53, s[0:1], 4
  s_load_dword s54, s[0:1], 8
  s_load_dword s55, s[0:1], 12
  s_load_dwordx2 s[56:57], s[0:1], 140
  s_load_dwordx2 s[58:59], s[0:1], 148
  s_load_dwordx2 s[60:61], s[0:1], 156
  s_load_dwordx2 s[62:63], s[0:1], 164
  s_waitcnt lgkmcnt(0)
  s_mov_b32 s69, 1
  s_lshr_b32 s80, s52, 30
  s_cmp_eq_u32 s80, 0
  s_cbranch_scc1 batch_route_valid
  s_cmp_eq_u32 s80, 3
  s_cbranch_scc0 probe_end
batch_route_valid:
  s_and_b32 s81, s53, 4095
  s_cmp_eq_u32 s81, 1
  s_cbranch_scc0 probe_end
  s_cmp_eq_u32 s20, 0
  s_cbranch_scc1 probe_end
  s_cmp_eq_u32 s21, 0
  s_cbranch_scc1 probe_end
  s_lshr_b32 s77, s20, 5
  s_and_b32 s64, s20, 31
  s_cmp_lg_u32 s64, 0
  s_addc_u32 s77, s77, 0
  s_lshr_b32 s78, s21, 5
  s_and_b32 s64, s21, 31
  s_cmp_lg_u32 s64, 0
  s_addc_u32 s78, s78, 0
  s_mov_b32 s76, s2
  s_mov_b32 s79, 0
  s_mov_b32 s2, 0
  s_mov_b32 s66, 31
normal_m_divide_loop:
  s_lshr_b32 s67, s76, s66
  s_and_b32 s67, s67, 1
  s_lshr_b32 s64, s2, 31
  s_lshl_b32 s2, s2, 1
  s_or_b32 s2, s2, s67
  s_cmp_lg_u32 s64, 0
  s_cbranch_scc1 normal_m_divide_subtract
  s_cmp_ge_u32 s2, s77
  s_cbranch_scc0 normal_m_divide_next
normal_m_divide_subtract:
  s_sub_u32 s2, s2, s77
  s_lshl_b32 s67, 1, s66
  s_or_b32 s79, s79, s67
normal_m_divide_next:
  s_sub_i32 s66, s66, 1
  s_cmp_ge_i32 s66, 0
  s_cbranch_scc1 normal_m_divide_loop
  s_mov_b32 s4, 0
  s_mov_b32 s3, 0
  s_mov_b32 s66, 31
normal_n_divide_loop:
  s_lshr_b32 s67, s79, s66
  s_and_b32 s67, s67, 1
  s_lshr_b32 s64, s3, 31
  s_lshl_b32 s3, s3, 1
  s_or_b32 s3, s3, s67
  s_cmp_lg_u32 s64, 0
  s_cbranch_scc1 normal_n_divide_subtract
  s_cmp_ge_u32 s3, s78
  s_cbranch_scc0 normal_n_divide_next
normal_n_divide_subtract:
  s_sub_u32 s3, s3, s78
  s_lshl_b32 s67, 1, s66
  s_or_b32 s4, s4, s67
normal_n_divide_next:
  s_sub_i32 s66, s66, 1
  s_cmp_ge_i32 s66, 0
  s_cbranch_scc1 normal_n_divide_loop
  s_cmp_ge_u32 s4, s23
  s_cbranch_scc1 probe_end
  v_cmp_eq_f32 vcc, s30, 0.0
  s_cbranch_vccz alpha_nonzero
  s_mov_b32 s22, 0
alpha_nonzero:
  s_cmp_eq_u32 s80, 3
  s_cbranch_scc0 batch_strided
  s_cmp_eq_u32 s22, 0
  s_cbranch_scc1 batch_inputs_done
  s_mul_i32 s64, s4, 8
  s_mov_b32 s65, 0
  s_add_u32 s64, s64, s24
  s_addc_u32 s65, s65, s25
  s_load_dwordx2 s[24:25], s[64:65], 0
  s_waitcnt lgkmcnt(0)
  s_add_u32 s24, s24, s60
  s_addc_u32 s25, s25, s61
  s_mul_i32 s64, s4, 8
  s_mov_b32 s65, 0
  s_add_u32 s64, s64, s26
  s_addc_u32 s65, s65, s27
  s_load_dwordx2 s[26:27], s[64:65], 0
  s_waitcnt lgkmcnt(0)
  s_add_u32 s26, s26, s62
  s_addc_u32 s27, s27, s63
batch_inputs_done:
  s_mul_i32 s64, s4, 8
  s_mov_b32 s65, 0
  s_add_u32 s64, s64, s34
  s_addc_u32 s65, s65, s35
  s_load_dwordx2 s[34:35], s[64:65], 0
  s_waitcnt lgkmcnt(0)
  s_add_u32 s34, s34, s58
  s_addc_u32 s35, s35, s59
  s_mul_i32 s64, s4, 8
  s_mov_b32 s65, 0
  s_add_u32 s64, s64, s32
  s_addc_u32 s65, s65, s33
  s_load_dwordx2 s[32:33], s[64:65], 0
  s_waitcnt lgkmcnt(0)
  s_add_u32 s32, s32, s56
  s_addc_u32 s33, s33, s57
  s_branch batch_bases_done
batch_strided:
  s_mul_i32 s64, s4, s48
  s_mul_hi_u32 s65, s4, s48
  s_lshl_b64 s[64:65], s[64:65], 1
  s_add_u32 s24, s24, s64
  s_addc_u32 s25, s25, s65
  s_mul_i32 s64, s4, s49
  s_mul_hi_u32 s65, s4, s49
  s_lshl_b64 s[64:65], s[64:65], 1
  s_add_u32 s26, s26, s64
  s_addc_u32 s27, s27, s65
  s_mul_i32 s64, s4, s50
  s_mul_hi_u32 s65, s4, s50
  s_lshl_b64 s[64:65], s[64:65], 2
  s_add_u32 s32, s32, s64
  s_addc_u32 s33, s33, s65
  s_mul_i32 s64, s4, s51
  s_mul_hi_u32 s65, s4, s51
  s_lshl_b64 s[64:65], s[64:65], 2
  s_add_u32 s34, s34, s64
  s_addc_u32 s35, s35, s65
batch_bases_done:
  v_and_b32 v1, 15, v0
  v_lshrrev_b32 v4, 6, v0
  v_and_b32 v4, 1, v4
  v_lshlrev_b32 v4, 4, v4
  v_add_u32 v1, v4, v1
  s_lshl_b32 s74, s2, 5
  v_add_u32 v1, s74, v1
  v_and_b32 v2, 15, v0
  v_lshrrev_b32 v4, 7, v0
  v_lshlrev_b32 v4, 4, v4
  v_add_u32 v2, v4, v2
  s_lshl_b32 s74, s3, 5
  v_add_u32 v2, s74, v2
  v_and_b32 v3, 63, v0
  v_lshrrev_b32 v3, 4, v3
  v_lshlrev_b32 v3, 2, v3
  v_accvgpr_write_b32 acc0, 0
  v_accvgpr_write_b32 acc1, 0
  v_accvgpr_write_b32 acc2, 0
  v_accvgpr_write_b32 acc3, 0
  s_mov_b32 s68, 0
  s_cmp_eq_u32 s22, 0
  s_cbranch_scc1 compute_probe_end
compute_probe_loop:
  s_sub_u32 s74, s22, s68
  v_add_u32 v7, 0, v3
  v_mov_b32 v18, 0
  v_cmp_lt_u32 vcc, v1, s20
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v7, s74
  s_and_saveexec_b64 s[72:73], vcc
  v_add_u32 v7, s68, v7
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s28, v1
  v_mul_hi_u32 v11, s28, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s25
  v_add_co_u32 v8, vcc, s24, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v18, v[8:9]
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  v_add_u32 v7, 1, v3
  v_mov_b32 v19, 0
  v_cmp_lt_u32 vcc, v1, s20
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v7, s74
  s_and_saveexec_b64 s[72:73], vcc
  v_add_u32 v7, s68, v7
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s28, v1
  v_mul_hi_u32 v11, s28, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s25
  v_add_co_u32 v8, vcc, s24, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v19, v[8:9]
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  v_add_u32 v7, 2, v3
  v_mov_b32 v20, 0
  v_cmp_lt_u32 vcc, v1, s20
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v7, s74
  s_and_saveexec_b64 s[72:73], vcc
  v_add_u32 v7, s68, v7
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s28, v1
  v_mul_hi_u32 v11, s28, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s25
  v_add_co_u32 v8, vcc, s24, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v20, v[8:9]
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  v_add_u32 v7, 3, v3
  v_mov_b32 v21, 0
  v_cmp_lt_u32 vcc, v1, s20
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v7, s74
  s_and_saveexec_b64 s[72:73], vcc
  v_add_u32 v7, s68, v7
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s28, v1
  v_mul_hi_u32 v11, s28, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s25
  v_add_co_u32 v8, vcc, s24, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v21, v[8:9]
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_lshlrev_b32 v19, 16, v19
  v_or_b32 v14, v18, v19
  v_lshlrev_b32 v21, 16, v21
  v_or_b32 v15, v20, v21
  v_add_u32 v7, 0, v3
  v_mov_b32 v18, 0
  v_cmp_lt_u32 vcc, v2, s21
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v7, s74
  s_and_saveexec_b64 s[72:73], vcc
  v_add_u32 v7, s68, v7
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v2
  v_mul_hi_u32 v11, s69, v2
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s29, v7
  v_mul_hi_u32 v11, s29, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s27
  v_add_co_u32 v8, vcc, s26, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v18, v[8:9]
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  v_add_u32 v7, 1, v3
  v_mov_b32 v19, 0
  v_cmp_lt_u32 vcc, v2, s21
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v7, s74
  s_and_saveexec_b64 s[72:73], vcc
  v_add_u32 v7, s68, v7
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v2
  v_mul_hi_u32 v11, s69, v2
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s29, v7
  v_mul_hi_u32 v11, s29, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s27
  v_add_co_u32 v8, vcc, s26, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v19, v[8:9]
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  v_add_u32 v7, 2, v3
  v_mov_b32 v20, 0
  v_cmp_lt_u32 vcc, v2, s21
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v7, s74
  s_and_saveexec_b64 s[72:73], vcc
  v_add_u32 v7, s68, v7
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v2
  v_mul_hi_u32 v11, s69, v2
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s29, v7
  v_mul_hi_u32 v11, s29, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s27
  v_add_co_u32 v8, vcc, s26, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v20, v[8:9]
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  v_add_u32 v7, 3, v3
  v_mov_b32 v21, 0
  v_cmp_lt_u32 vcc, v2, s21
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v7, s74
  s_and_saveexec_b64 s[72:73], vcc
  v_add_u32 v7, s68, v7
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v2
  v_mul_hi_u32 v11, s69, v2
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s29, v7
  v_mul_hi_u32 v11, s29, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s27
  v_add_co_u32 v8, vcc, s26, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v21, v[8:9]
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_lshlrev_b32 v19, 16, v19
  v_or_b32 v16, v18, v19
  v_lshlrev_b32 v21, 16, v21
  v_or_b32 v17, v20, v21
  s_nop 1
  v_mfma_f32_16x16x16_f16 acc[0:3], v[16:17], v[14:15], acc[0:3]
  s_cmp_le_u32 s74, 16
  s_cbranch_scc1 compute_probe_end
  s_add_u32 s68, s68, 16
  s_branch compute_probe_loop
compute_probe_end:
  v_and_b32 v5, 63, v0
  v_lshrrev_b32 v5, 4, v5
  v_lshlrev_b32 v5, 2, v5
  v_lshrrev_b32 v7, 7, v0
  v_lshlrev_b32 v7, 4, v7
  v_add_u32 v5, v7, v5
  s_lshl_b32 s74, s3, 5
  v_add_u32 v5, s74, v5
  v_add_u32 v6, 0, v5
  v_cmp_lt_u32 vcc, v1, s20
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v6, s21
  s_and_saveexec_b64 s[72:73], vcc
  s_cbranch_execz output_probe_0_restore
  s_nop 8
  v_accvgpr_read_b32 v24, acc0
  v_mul_f32 v24, s30, v24
  v_mov_b32 v28, 1.0
  s_cmp_eq_u64 s[38:39], 0
  s_cbranch_scc1 output_probe_0_scale_end
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s39
  v_add_co_u32 v8, vcc, s38, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v28, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_0_scale_end:
  v_mul_f32 v24, v28, v24
  s_cmp_eq_u32 s31, 0
  s_cbranch_scc1 output_probe_0_beta_end
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s37, v6
  v_mul_hi_u32 v11, s37, v6
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s35
  v_add_co_u32 v8, vcc, s34, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v26, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_fmac_f32 v24, v26, s31
output_probe_0_beta_end:
  v_mov_b32 v27, 0
  s_cmp_eq_u64 s[40:41], 0
  s_cbranch_scc1 output_probe_0_bias_end
  s_mul_i32 s74, s43, s4
  v_add_u32 v7, s74, v1
  s_cmp_eq_u32 s42, 4
  s_cbranch_scc1 output_probe_0_bias_half
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s41
  v_add_co_u32 v8, vcc, s40, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v27, v[8:9]
  s_branch output_probe_0_bias_loaded
output_probe_0_bias_half:
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s41
  v_add_co_u32 v8, vcc, s40, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v27, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_cvt_f32_f16 v27, v27
output_probe_0_bias_loaded:
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_0_bias_end:
  v_add_f32 v24, v27, v24
  s_cmp_eq_u32 s46, 0
  s_cbranch_scc1 output_probe_0_activation_0
  s_cmp_eq_u32 s46, 3
  s_cbranch_scc1 output_probe_0_activation_3
  s_cmp_eq_u32 s46, 5
  s_cbranch_scc1 output_probe_0_activation_5
  s_cmp_eq_u32 s46, 6
  s_cbranch_scc1 output_probe_0_activation_6
  s_cmp_eq_u32 s46, 11
  s_cbranch_scc1 output_probe_0_activation_11
  s_cmp_eq_u32 s46, 13
  s_cbranch_scc1 output_probe_0_activation_13
  s_branch output_probe_0_activation_end
output_probe_0_activation_0:
  s_branch output_probe_0_activation_end
output_probe_0_activation_3:
  v_mul_f32 v25, 0x3d372713, v24
  v_fma_f32 v25, v24, v25, 1.0
  v_mul_f32 v25, v24, v25
  v_mul_f32 v25, 0x40135761, v25
  v_exp_f32 v25, v25
  s_nop 0
  v_add_f32 v25, 1.0, v25
  v_rcp_f32 v25, v25
  s_nop 0
  v_fma_f32 v25, -2.0, v25, 2.0
  v_mul_f32 v25, v24, v25
  v_mul_f32 v24, 0.5, v25
  s_branch output_probe_0_activation_end
output_probe_0_activation_5:
  v_max_f32 v24, v24, 0
  s_branch output_probe_0_activation_end
output_probe_0_activation_6:
  v_mul_f32 v24, 0xbfb8aa3b, v24
  v_exp_f32 v24, v24
  s_nop 0
  v_add_f32 v24, 1.0, v24
  v_rcp_f32 v24, v24
  s_nop 0
  s_branch output_probe_0_activation_end
output_probe_0_activation_11:
  v_mul_f32 v25, 0xbfb8aa3b, v24
  v_exp_f32 v25, v25
  s_nop 0
  v_add_f32 v25, 1.0, v25
  v_rcp_f32 v25, v25
  s_nop 0
  v_mul_f32 v24, v24, v25
  s_branch output_probe_0_activation_end
output_probe_0_activation_13:
  v_min_f32 v24, s45, v24
  v_max_f32 v24, s44, v24
  s_branch output_probe_0_activation_end
output_probe_0_activation_end:
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s36, v6
  v_mul_hi_u32 v11, s36, v6
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s33
  v_add_co_u32 v8, vcc, s32, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_store_dword v[8:9], v24
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_0_restore:
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  v_add_u32 v6, 1, v5
  v_cmp_lt_u32 vcc, v1, s20
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v6, s21
  s_and_saveexec_b64 s[72:73], vcc
  s_cbranch_execz output_probe_1_restore
  s_nop 8
  v_accvgpr_read_b32 v24, acc1
  v_mul_f32 v24, s30, v24
  v_mov_b32 v28, 1.0
  s_cmp_eq_u64 s[38:39], 0
  s_cbranch_scc1 output_probe_1_scale_end
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s39
  v_add_co_u32 v8, vcc, s38, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v28, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_1_scale_end:
  v_mul_f32 v24, v28, v24
  s_cmp_eq_u32 s31, 0
  s_cbranch_scc1 output_probe_1_beta_end
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s37, v6
  v_mul_hi_u32 v11, s37, v6
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s35
  v_add_co_u32 v8, vcc, s34, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v26, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_fmac_f32 v24, v26, s31
output_probe_1_beta_end:
  v_mov_b32 v27, 0
  s_cmp_eq_u64 s[40:41], 0
  s_cbranch_scc1 output_probe_1_bias_end
  s_mul_i32 s74, s43, s4
  v_add_u32 v7, s74, v1
  s_cmp_eq_u32 s42, 4
  s_cbranch_scc1 output_probe_1_bias_half
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s41
  v_add_co_u32 v8, vcc, s40, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v27, v[8:9]
  s_branch output_probe_1_bias_loaded
output_probe_1_bias_half:
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s41
  v_add_co_u32 v8, vcc, s40, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v27, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_cvt_f32_f16 v27, v27
output_probe_1_bias_loaded:
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_1_bias_end:
  v_add_f32 v24, v27, v24
  s_cmp_eq_u32 s46, 0
  s_cbranch_scc1 output_probe_1_activation_0
  s_cmp_eq_u32 s46, 3
  s_cbranch_scc1 output_probe_1_activation_3
  s_cmp_eq_u32 s46, 5
  s_cbranch_scc1 output_probe_1_activation_5
  s_cmp_eq_u32 s46, 6
  s_cbranch_scc1 output_probe_1_activation_6
  s_cmp_eq_u32 s46, 11
  s_cbranch_scc1 output_probe_1_activation_11
  s_cmp_eq_u32 s46, 13
  s_cbranch_scc1 output_probe_1_activation_13
  s_branch output_probe_1_activation_end
output_probe_1_activation_0:
  s_branch output_probe_1_activation_end
output_probe_1_activation_3:
  v_mul_f32 v25, 0x3d372713, v24
  v_fma_f32 v25, v24, v25, 1.0
  v_mul_f32 v25, v24, v25
  v_mul_f32 v25, 0x40135761, v25
  v_exp_f32 v25, v25
  s_nop 0
  v_add_f32 v25, 1.0, v25
  v_rcp_f32 v25, v25
  s_nop 0
  v_fma_f32 v25, -2.0, v25, 2.0
  v_mul_f32 v25, v24, v25
  v_mul_f32 v24, 0.5, v25
  s_branch output_probe_1_activation_end
output_probe_1_activation_5:
  v_max_f32 v24, v24, 0
  s_branch output_probe_1_activation_end
output_probe_1_activation_6:
  v_mul_f32 v24, 0xbfb8aa3b, v24
  v_exp_f32 v24, v24
  s_nop 0
  v_add_f32 v24, 1.0, v24
  v_rcp_f32 v24, v24
  s_nop 0
  s_branch output_probe_1_activation_end
output_probe_1_activation_11:
  v_mul_f32 v25, 0xbfb8aa3b, v24
  v_exp_f32 v25, v25
  s_nop 0
  v_add_f32 v25, 1.0, v25
  v_rcp_f32 v25, v25
  s_nop 0
  v_mul_f32 v24, v24, v25
  s_branch output_probe_1_activation_end
output_probe_1_activation_13:
  v_min_f32 v24, s45, v24
  v_max_f32 v24, s44, v24
  s_branch output_probe_1_activation_end
output_probe_1_activation_end:
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s36, v6
  v_mul_hi_u32 v11, s36, v6
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s33
  v_add_co_u32 v8, vcc, s32, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_store_dword v[8:9], v24
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_1_restore:
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  v_add_u32 v6, 2, v5
  v_cmp_lt_u32 vcc, v1, s20
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v6, s21
  s_and_saveexec_b64 s[72:73], vcc
  s_cbranch_execz output_probe_2_restore
  s_nop 8
  v_accvgpr_read_b32 v24, acc2
  v_mul_f32 v24, s30, v24
  v_mov_b32 v28, 1.0
  s_cmp_eq_u64 s[38:39], 0
  s_cbranch_scc1 output_probe_2_scale_end
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s39
  v_add_co_u32 v8, vcc, s38, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v28, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_2_scale_end:
  v_mul_f32 v24, v28, v24
  s_cmp_eq_u32 s31, 0
  s_cbranch_scc1 output_probe_2_beta_end
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s37, v6
  v_mul_hi_u32 v11, s37, v6
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s35
  v_add_co_u32 v8, vcc, s34, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v26, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_fmac_f32 v24, v26, s31
output_probe_2_beta_end:
  v_mov_b32 v27, 0
  s_cmp_eq_u64 s[40:41], 0
  s_cbranch_scc1 output_probe_2_bias_end
  s_mul_i32 s74, s43, s4
  v_add_u32 v7, s74, v1
  s_cmp_eq_u32 s42, 4
  s_cbranch_scc1 output_probe_2_bias_half
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s41
  v_add_co_u32 v8, vcc, s40, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v27, v[8:9]
  s_branch output_probe_2_bias_loaded
output_probe_2_bias_half:
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s41
  v_add_co_u32 v8, vcc, s40, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v27, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_cvt_f32_f16 v27, v27
output_probe_2_bias_loaded:
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_2_bias_end:
  v_add_f32 v24, v27, v24
  s_cmp_eq_u32 s46, 0
  s_cbranch_scc1 output_probe_2_activation_0
  s_cmp_eq_u32 s46, 3
  s_cbranch_scc1 output_probe_2_activation_3
  s_cmp_eq_u32 s46, 5
  s_cbranch_scc1 output_probe_2_activation_5
  s_cmp_eq_u32 s46, 6
  s_cbranch_scc1 output_probe_2_activation_6
  s_cmp_eq_u32 s46, 11
  s_cbranch_scc1 output_probe_2_activation_11
  s_cmp_eq_u32 s46, 13
  s_cbranch_scc1 output_probe_2_activation_13
  s_branch output_probe_2_activation_end
output_probe_2_activation_0:
  s_branch output_probe_2_activation_end
output_probe_2_activation_3:
  v_mul_f32 v25, 0x3d372713, v24
  v_fma_f32 v25, v24, v25, 1.0
  v_mul_f32 v25, v24, v25
  v_mul_f32 v25, 0x40135761, v25
  v_exp_f32 v25, v25
  s_nop 0
  v_add_f32 v25, 1.0, v25
  v_rcp_f32 v25, v25
  s_nop 0
  v_fma_f32 v25, -2.0, v25, 2.0
  v_mul_f32 v25, v24, v25
  v_mul_f32 v24, 0.5, v25
  s_branch output_probe_2_activation_end
output_probe_2_activation_5:
  v_max_f32 v24, v24, 0
  s_branch output_probe_2_activation_end
output_probe_2_activation_6:
  v_mul_f32 v24, 0xbfb8aa3b, v24
  v_exp_f32 v24, v24
  s_nop 0
  v_add_f32 v24, 1.0, v24
  v_rcp_f32 v24, v24
  s_nop 0
  s_branch output_probe_2_activation_end
output_probe_2_activation_11:
  v_mul_f32 v25, 0xbfb8aa3b, v24
  v_exp_f32 v25, v25
  s_nop 0
  v_add_f32 v25, 1.0, v25
  v_rcp_f32 v25, v25
  s_nop 0
  v_mul_f32 v24, v24, v25
  s_branch output_probe_2_activation_end
output_probe_2_activation_13:
  v_min_f32 v24, s45, v24
  v_max_f32 v24, s44, v24
  s_branch output_probe_2_activation_end
output_probe_2_activation_end:
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s36, v6
  v_mul_hi_u32 v11, s36, v6
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s33
  v_add_co_u32 v8, vcc, s32, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_store_dword v[8:9], v24
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_2_restore:
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
  v_add_u32 v6, 3, v5
  v_cmp_lt_u32 vcc, v1, s20
  s_and_saveexec_b64 s[70:71], vcc
  v_cmp_lt_u32 vcc, v6, s21
  s_and_saveexec_b64 s[72:73], vcc
  s_cbranch_execz output_probe_3_restore
  s_nop 8
  v_accvgpr_read_b32 v24, acc3
  v_mul_f32 v24, s30, v24
  v_mov_b32 v28, 1.0
  s_cmp_eq_u64 s[38:39], 0
  s_cbranch_scc1 output_probe_3_scale_end
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s39
  v_add_co_u32 v8, vcc, s38, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v28, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_3_scale_end:
  v_mul_f32 v24, v28, v24
  s_cmp_eq_u32 s31, 0
  s_cbranch_scc1 output_probe_3_beta_end
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s37, v6
  v_mul_hi_u32 v11, s37, v6
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s35
  v_add_co_u32 v8, vcc, s34, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v26, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_fmac_f32 v24, v26, s31
output_probe_3_beta_end:
  v_mov_b32 v27, 0
  s_cmp_eq_u64 s[40:41], 0
  s_cbranch_scc1 output_probe_3_bias_end
  s_mul_i32 s74, s43, s4
  v_add_u32 v7, s74, v1
  s_cmp_eq_u32 s42, 4
  s_cbranch_scc1 output_probe_3_bias_half
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s41
  v_add_co_u32 v8, vcc, s40, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_dword v27, v[8:9]
  s_branch output_probe_3_bias_loaded
output_probe_3_bias_half:
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v7
  v_mul_hi_u32 v11, s69, v7
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 1, v[8:9]
  v_mov_b32 v11, s41
  v_add_co_u32 v8, vcc, s40, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_load_ushort v27, v[8:9]
  s_waitcnt vmcnt(0) lgkmcnt(0)
  v_cvt_f32_f16 v27, v27
output_probe_3_bias_loaded:
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_3_bias_end:
  v_add_f32 v24, v27, v24
  s_cmp_eq_u32 s46, 0
  s_cbranch_scc1 output_probe_3_activation_0
  s_cmp_eq_u32 s46, 3
  s_cbranch_scc1 output_probe_3_activation_3
  s_cmp_eq_u32 s46, 5
  s_cbranch_scc1 output_probe_3_activation_5
  s_cmp_eq_u32 s46, 6
  s_cbranch_scc1 output_probe_3_activation_6
  s_cmp_eq_u32 s46, 11
  s_cbranch_scc1 output_probe_3_activation_11
  s_cmp_eq_u32 s46, 13
  s_cbranch_scc1 output_probe_3_activation_13
  s_branch output_probe_3_activation_end
output_probe_3_activation_0:
  s_branch output_probe_3_activation_end
output_probe_3_activation_3:
  v_mul_f32 v25, 0x3d372713, v24
  v_fma_f32 v25, v24, v25, 1.0
  v_mul_f32 v25, v24, v25
  v_mul_f32 v25, 0x40135761, v25
  v_exp_f32 v25, v25
  s_nop 0
  v_add_f32 v25, 1.0, v25
  v_rcp_f32 v25, v25
  s_nop 0
  v_fma_f32 v25, -2.0, v25, 2.0
  v_mul_f32 v25, v24, v25
  v_mul_f32 v24, 0.5, v25
  s_branch output_probe_3_activation_end
output_probe_3_activation_5:
  v_max_f32 v24, v24, 0
  s_branch output_probe_3_activation_end
output_probe_3_activation_6:
  v_mul_f32 v24, 0xbfb8aa3b, v24
  v_exp_f32 v24, v24
  s_nop 0
  v_add_f32 v24, 1.0, v24
  v_rcp_f32 v24, v24
  s_nop 0
  s_branch output_probe_3_activation_end
output_probe_3_activation_11:
  v_mul_f32 v25, 0xbfb8aa3b, v24
  v_exp_f32 v25, v25
  s_nop 0
  v_add_f32 v25, 1.0, v25
  v_rcp_f32 v25, v25
  s_nop 0
  v_mul_f32 v24, v24, v25
  s_branch output_probe_3_activation_end
output_probe_3_activation_13:
  v_min_f32 v24, s45, v24
  v_max_f32 v24, s44, v24
  s_branch output_probe_3_activation_end
output_probe_3_activation_end:
  v_mov_b32 v8, 0
  v_mov_b32 v9, 0
  v_mul_lo_u32 v10, s69, v1
  v_mul_hi_u32 v11, s69, v1
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_mul_lo_u32 v10, s36, v6
  v_mul_hi_u32 v11, s36, v6
  v_add_co_u32 v8, vcc, v8, v10
  v_addc_co_u32 v9, vcc, v9, v11, vcc
  v_lshlrev_b64 v[8:9], 2, v[8:9]
  v_mov_b32 v11, s33
  v_add_co_u32 v8, vcc, s32, v8
  v_addc_co_u32 v9, vcc, v11, v9, vcc
  flat_store_dword v[8:9], v24
  s_waitcnt vmcnt(0) lgkmcnt(0)
output_probe_3_restore:
  s_mov_b64 exec, s[72:73]
  s_mov_b64 exec, s[70:71]
probe_end:
  s_endpgm
.size native_mfma_batched_probe_not_k0, .-native_mfma_batched_probe_not_k0
.section .rodata,#alloc
.p2align 6
.amdhsa_kernel native_mfma_batched_probe_not_k0
  .amdhsa_user_sgpr_kernarg_segment_ptr 1
  .amdhsa_kernarg_size 176
  .amdhsa_accum_offset 32
  .amdhsa_next_free_vgpr 36
  .amdhsa_next_free_sgpr 82
  .amdhsa_group_segment_fixed_size 0
  .amdhsa_private_segment_fixed_size 0
  .amdhsa_system_sgpr_workgroup_id_x 1
  .amdhsa_system_sgpr_workgroup_id_y 1
  .amdhsa_system_sgpr_workgroup_id_z 1
  .amdhsa_system_vgpr_workitem_id 0
  .amdhsa_float_denorm_mode_32 3
  .amdhsa_float_denorm_mode_16_64 3
.end_amdhsa_kernel
.amdgpu_metadata
---
amdhsa.version: [1, 1]
amdhsa.kernels:
  - .name: native_mfma_batched_probe_not_k0
    .symbol: 'native_mfma_batched_probe_not_k0.kd'
    .args:
      - .name: 'Gemm info'
        .size: 4
        .offset: 0
        .value_kind: by_value
        .value_type: u32
      - .name: 'kernel info0'
        .size: 4
        .offset: 4
        .value_kind: by_value
        .value_type: u32
      - .name: 'kernel info1'
        .size: 4
        .offset: 8
        .value_kind: by_value
        .value_type: u32
      - .name: 'numWG'
        .size: 4
        .offset: 12
        .value_kind: by_value
        .value_type: u32
      - .name: 'SizesFree0'
        .size: 4
        .offset: 16
        .value_kind: by_value
        .value_type: u32
      - .name: 'SizesFree1'
        .size: 4
        .offset: 20
        .value_kind: by_value
        .value_type: u32
      - .name: 'SizesFree2'
        .size: 4
        .offset: 24
        .value_kind: by_value
        .value_type: u32
      - .name: 'SizesSum0'
        .size: 4
        .offset: 28
        .value_kind: by_value
        .value_type: u32
      - .name: 'A'
        .size: 8
        .offset: 32
        .value_kind: global_buffer
        .value_type: f16
        .address_space: generic
      - .name: 'B'
        .size: 8
        .offset: 40
        .value_kind: global_buffer
        .value_type: f16
        .address_space: generic
      - .name: 'strideA0'
        .size: 4
        .offset: 48
        .value_kind: by_value
        .value_type: u32
      - .name: 'strideA1'
        .size: 4
        .offset: 52
        .value_kind: by_value
        .value_type: u32
      - .name: 'strideB0'
        .size: 4
        .offset: 56
        .value_kind: by_value
        .value_type: u32
      - .name: 'strideB1'
        .size: 4
        .offset: 60
        .value_kind: by_value
        .value_type: u32
      - .name: 'alpha'
        .size: 4
        .offset: 64
        .value_kind: by_value
        .value_type: f32
      - .name: 'beta'
        .size: 4
        .offset: 68
        .value_kind: by_value
        .value_type: f32
      - .name: 'D'
        .size: 8
        .offset: 72
        .value_kind: global_buffer
        .value_type: f32
        .address_space: generic
      - .name: 'C'
        .size: 8
        .offset: 80
        .value_kind: global_buffer
        .value_type: f32
        .address_space: generic
      - .name: 'strideD0'
        .size: 4
        .offset: 88
        .value_kind: by_value
        .value_type: u32
      - .name: 'strideD1'
        .size: 4
        .offset: 92
        .value_kind: by_value
        .value_type: u32
      - .name: 'strideC0'
        .size: 4
        .offset: 96
        .value_kind: by_value
        .value_type: u32
      - .name: 'strideC1'
        .size: 4
        .offset: 100
        .value_kind: by_value
        .value_type: u32
      - .name: 'AddressScaleAlphaVec'
        .size: 8
        .offset: 104
        .value_kind: global_buffer
        .value_type: f32
        .address_space: generic
      - .name: 'bias'
        .size: 8
        .offset: 112
        .value_kind: global_buffer
        .value_type: void
        .address_space: generic
      - .name: 'biasType'
        .size: 4
        .offset: 120
        .value_kind: by_value
        .value_type: u32
      - .name: 'StrideBias'
        .size: 4
        .offset: 124
        .value_kind: by_value
        .value_type: u32
      - .name: 'activationAlpha'
        .size: 4
        .offset: 128
        .value_kind: by_value
        .value_type: f32
      - .name: 'activationBeta'
        .size: 4
        .offset: 132
        .value_kind: by_value
        .value_type: f32
      - .name: 'activationType'
        .size: 4
        .offset: 136
        .value_kind: by_value
        .value_type: u32
      - .name: 'batchOffsetD'
        .size: 8
        .offset: 140
        .value_kind: by_value
        .value_type: u64
      - .name: 'batchOffsetC'
        .size: 8
        .offset: 148
        .value_kind: by_value
        .value_type: u64
      - .name: 'batchOffsetA'
        .size: 8
        .offset: 156
        .value_kind: by_value
        .value_type: u64
      - .name: 'batchOffsetB'
        .size: 8
        .offset: 164
        .value_kind: by_value
        .value_type: u64
    .group_segment_fixed_size: 0
    .kernarg_segment_align: 8
    .kernarg_segment_size: 176
    .max_flat_workgroup_size: 256
    .private_segment_fixed_size: 0
    .agpr_count: 4
    .sgpr_count: 82
    .sgpr_spill_count: 0
    .vgpr_count: 29
    .vgpr_spill_count: 0
    .wavefront_size: 64
...
.end_amdgpu_metadata
