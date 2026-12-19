	.amdgcn_target "amdgcn-amd-amdhsa--gfx90a"
	.text
	.globl scratch_witness
	.p2align 8
	.type scratch_witness,@function
scratch_witness:
	s_load_dwordx2 s[8:9], s[4:5], 0x0
	v_lshlrev_b32_e32 v1, 5, v0
	v_mov_b32_e32 v2, s0
	v_mov_b32_e32 v3, s1
	v_mov_b32_e32 v4, s2
	v_mov_b32_e32 v5, s3
	v_add_u32_e32 v6, 0x42, v0
	s_waitcnt lgkmcnt(0)
	global_store_dwordx4 v1, v[2:5], s[8:9]
	buffer_store_dword v6, off, s[0:3], 0
	s_waitcnt vmcnt(0)
	v_mov_b32_e32 v6, 0xffffffff
	buffer_load_dword v6, off, s[0:3], 0
	s_waitcnt vmcnt(0)
	global_store_dword v1, v6, s[8:9] offset:16
	s_waitcnt vmcnt(0)
	s_endpgm
	.section .rodata,#alloc
	.p2align 6
	.amdhsa_kernel scratch_witness
		.amdhsa_group_segment_fixed_size 0
		.amdhsa_private_segment_fixed_size 64
		.amdhsa_kernarg_size 8
		.amdhsa_user_sgpr_count 6
		.amdhsa_user_sgpr_private_segment_buffer 1
		.amdhsa_user_sgpr_kernarg_segment_ptr 1
		.amdhsa_system_sgpr_workgroup_id_x 0
		.amdhsa_system_vgpr_workitem_id 0
		.amdhsa_system_sgpr_private_segment_wavefront_offset 1
		.amdhsa_next_free_vgpr 7
		.amdhsa_next_free_sgpr 10
		.amdhsa_accum_offset 8
	.end_amdhsa_kernel
	.text
	.size scratch_witness, .-scratch_witness
