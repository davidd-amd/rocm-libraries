
/******************************************/
/* Begin Kernel                           */
/******************************************/
.amdgcn_target "amdgcn-amd-amdhsa--gfx950"
.text
.protected Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_8_1_WGMXCC1
.globl Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_8_1_WGMXCC1
.p2align 8
.type Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_8_1_WGMXCC1,@function
.section .rodata,#alloc
.p2align 6
.amdhsa_kernel Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_8_1_WGMXCC1
  .amdhsa_user_sgpr_kernarg_segment_ptr 1
  .amdhsa_accum_offset 56 // accvgpr offset
  .amdhsa_next_free_vgpr 60 // vgprs
  .amdhsa_next_free_sgpr 76 // sgprs
  .amdhsa_group_segment_fixed_size 12672 // lds bytes
  .amdhsa_private_segment_fixed_size 0
  .amdhsa_system_sgpr_workgroup_id_x 1
  .amdhsa_system_sgpr_workgroup_id_y 1
  .amdhsa_system_sgpr_workgroup_id_z 1
  .amdhsa_system_vgpr_workitem_id 0
  .amdhsa_float_denorm_mode_32 3
  .amdhsa_float_denorm_mode_16_64 3
  .amdhsa_user_sgpr_count 13
  .amdhsa_user_sgpr_kernarg_preload_length 11
  .amdhsa_user_sgpr_kernarg_preload_offset 0
.end_amdhsa_kernel
.text
/* Num VGPR   =53 */
/* Num AccVGPR=4 */
/* Num SGPR   =76 */

/******************************************/
/* Optimizations and Config:              */
/******************************************/
/* ThreadTile= 4 x 1 */
/* SubGroup= 8 x 32 */
/* VectorWidthA=1 */
/* VectorWidthB=1 */
/* GlobalReadVectorWidthA=1, GlobalReadVectorWidthB=1 */
/* DirectToLdsA=False */
/* DirectToLdsB=False */
/* UseSgprForGRO=True */
.amdgpu_metadata
---
custom.config:
  InternalSupportParams:
    KernArgsVersion: 3
amdhsa.version:
  - 1
  - 1
amdhsa.kernels:
  - .name: Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_8_1_WGMXCC1
    .symbol: 'Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_8_1_WGMXCC1.kd'
    .language:                   OpenCL C
    .language_version:
      - 2
      - 0
    .args:
      - .name:            Gemm info
        .size:            4
        .offset:          0
        .value_kind:      by_value
        .value_type:      u32
      - .name:            kernel info0
        .size:            4
        .offset:          4
        .value_kind:      by_value
        .value_type:      u32
      - .name:            kernel info1
        .size:            4
        .offset:          8
        .value_kind:      by_value
        .value_type:      u32
      - .name:            numWG
        .size:            4
        .offset:          12
        .value_kind:      by_value
        .value_type:      u32
      - .name:            SizesFree0
        .size:            4
        .offset:          16
        .value_kind:      by_value
        .value_type:      u32
      - .name:            SizesFree1
        .size:            4
        .offset:          20
        .value_kind:      by_value
        .value_type:      u32
      - .name:            SizesFree2
        .size:            4
        .offset:          24
        .value_kind:      by_value
        .value_type:      u32
      - .name:            SizesSum0
        .size:            4
        .offset:          28
        .value_kind:      by_value
        .value_type:      u32
      - .name:            A
        .size:            8
        .offset:          32
        .value_kind:      global_buffer
        .value_type:      f16
        .address_space:   generic
      - .name:            B
        .size:            8
        .offset:          40
        .value_kind:      global_buffer
        .value_type:      f16
        .address_space:   generic
      - .name:            strideA0
        .size:            4
        .offset:          48
        .value_kind:      by_value
        .value_type:      u32
      - .name:            strideA1
        .size:            4
        .offset:          52
        .value_kind:      by_value
        .value_type:      u32
      - .name:            strideB0
        .size:            4
        .offset:          56
        .value_kind:      by_value
        .value_type:      u32
      - .name:            strideB1
        .size:            4
        .offset:          60
        .value_kind:      by_value
        .value_type:      u32
      - .name:            alpha
        .size:            4
        .offset:          64
        .value_kind:      by_value
        .value_type:      f32
      - .name:            beta
        .size:            4
        .offset:          68
        .value_kind:      by_value
        .value_type:      f32
      - .name:            D
        .size:            8
        .offset:          72
        .value_kind:      global_buffer
        .value_type:      f32
        .address_space:   generic
      - .name:            C
        .size:            8
        .offset:          80
        .value_kind:      global_buffer
        .value_type:      f32
        .address_space:   generic
      - .name:            strideD0
        .size:            4
        .offset:          88
        .value_kind:      by_value
        .value_type:      u32
      - .name:            strideD1
        .size:            4
        .offset:          92
        .value_kind:      by_value
        .value_type:      u32
      - .name:            strideC0
        .size:            4
        .offset:          96
        .value_kind:      by_value
        .value_type:      u32
      - .name:            strideC1
        .size:            4
        .offset:          100
        .value_kind:      by_value
        .value_type:      u32
      - .name:            AddressScaleAlphaVec
        .size:            8
        .offset:          104
        .value_kind:      global_buffer
        .value_type:      f32
        .address_space:   generic
      - .name:            bias
        .size:            8
        .offset:          112
        .value_kind:      global_buffer
        .value_type:      void
        .address_space:   generic
      - .name:            biasType
        .size:            4
        .offset:          120
        .value_kind:      by_value
        .value_type:      u32
      - .name:            StrideBias
        .size:            4
        .offset:          124
        .value_kind:      by_value
        .value_type:      u32
      - .name:            activationAlpha
        .size:            4
        .offset:          128
        .value_kind:      by_value
        .value_type:      f32
      - .name:            activationBeta
        .size:            4
        .offset:          132
        .value_kind:      by_value
        .value_type:      f32
      - .name:            activationType
        .size:            4
        .offset:          136
        .value_kind:      by_value
        .value_type:      u32
      - .name:            batchOffsetD
        .size:            8
        .offset:          140
        .value_kind:      by_value
        .value_type:      u64
      - .name:            batchOffsetC
        .size:            8
        .offset:          148
        .value_kind:      by_value
        .value_type:      u64
      - .name:            batchOffsetA
        .size:            8
        .offset:          156
        .value_kind:      by_value
        .value_type:      u64
      - .name:            batchOffsetB
        .size:            8
        .offset:          164
        .value_kind:      by_value
        .value_type:      u64
    .group_segment_fixed_size:   12672
    .kernarg_segment_align:      8
    .kernarg_segment_size:       176
    .max_flat_workgroup_size:    256
    .private_segment_fixed_size: 0
    .sgpr_count:                 76
    .sgpr_spill_count:           0
    .vgpr_count:                 53
    .vgpr_spill_count:           0
    .wavefront_size:             64
...
.end_amdgpu_metadata
Cijk_Alik_Bjlk_HSS_BH_Bias_HA_S_SAV_UserArgs_MT32x32x32_MI16x16x1_SN_LDSB0_AFC0_AG0_AGGSUA0_AGNTAB0_AFEM1_AFEM1_ASEM1_BL1_BS1_CD1_1_CLR1_CLS0_CADS0_DTLA0_DTLB0_DTLM0_DTVA0_DTVB0_DTVMXSA0_DTVMXSB0_DTVSM0_DPLB0_EPS0_ELFLR0_EMLLn1_FDSI0_GRPM1_GRVWA1_GRVWB1_GSUAMB_GLS0_HPLR0_ISA950_ICIW0_IU1_IA0_K1_LDSSI0_LDSTI0_LBSPPA128_LBSPPB256_LBSPPMXSA0_LBSPPMXSB0_LBSPPM0_LPA4_LPB16_LPMXSA0_LPMXSB0_LPM0_LRVW4_LWPMn1_MIAV0_MIWT1_1_MXLIBL_MXSFNS_MO40_MGRIPM3_NTn1_NTA0_NTB0_NTC0_NTD0_NTE0_NTG0_NTMXSA0_NTMXSB0_NTM0_NTWS0_NVn1_NVA0_NVB0_NVC0_NVD0_NVE0_NVG0_NVMXSA0_NVMXSB0_NVM0_NVWS0_NEPBS2_NLCA1_NLCB1_ONLL1_PAP0_PGL0_PGR2_PLR1_PKA1_RAP0_SGROB0_SIA3_SS1_SPO1_SRVW0_SSO0_SVW1_SNLL0_SIP1_SGRO0_TDMI0_TDMIM0_TDMLWS0_TDMPLB0_TDMS0_TIN0_THn1_THA0_THB0_THC0_THD0_THE0_THG0_THMXSA0_THMXSB0_THM0_THWS0_TPSN_TLDS1_TLDSMn1_ULSGRO0_USL1_USLMX0_UDFMAC0_UIOFGRO0_UPLRP0_USFGROn1_USI0_VSn1_VWA1_VWB1_WSGRA0_WSGRB0_WS64_WG32_8_1_WGMXCC1:
label_ASM_Start:  /// Main body of the asm kernel

/******************************************/
/* VGPR Assignments for MX                */
/******************************************/
.set vgprMXSBase, 0

/******************************************/
/* VGPR Macro Assignments for MX          */
/******************************************/

/******************************************/
/* VGPR Assignments                       */
/******************************************/
/* ValuC range: [0-0), serializedStore enabled */
.set vgprValuC, 0
/* ValuA/B   Xn=PLR buffer idx,  In=InnerUnroll idx */
.set vgprBase, 6
.set vgprLocalWriteAddrA, 2
.set vgprLocalWriteAddrB, 3
.set vgprGlobalReadOffsetA, 0
.set vgprGlobalReadOffsetB, 1
.set vgprLocalReadAddrA, 4
.set vgprLocalReadAddrB, 5
.set vgprSerial, 26

/******************************************/
/* VGPR Macro Assignments                 */
/******************************************/
.set vgprValuA_X0_I0_BASE, vgprBase+0
.set vgprValuB_X0_I0_BASE, vgprBase+4
.set vgprValuB_X0_I0_D0_PACK, vgprBase+8
.set vgprG2LA_BASE, vgprBase+12
.set vgprG2LB_BASE, vgprBase+16
.set vgprValuA_X0_I0, vgprValuA_X0_I0_BASE+0
.set vgprValuA_X1_I0, vgprValuA_X0_I0_BASE+2
.set vgprValuB_X0_I0, vgprValuB_X0_I0_BASE+0
.set vgprValuB_X1_I0, vgprValuB_X0_I0_BASE+2
.set vgprValuB_X0_I0_D1, vgprValuB_X0_I0_D0_PACK+0
.set vgprValuB_X1_I0_D1, vgprValuB_X0_I0_D0_PACK+2
.set vgprG2LA, vgprG2LA_BASE+0
.set vgprG2LB, vgprG2LB_BASE+0

/******************************************/
/* SGPR Assignments                       */
/******************************************/
.set sgprKernArgAddress, 0
.set sgprWorkGroup0, 2
.set sgprWorkGroup1, 3
.set sgprWorkGroup2, 4
.set sgprArgType, 5
.set sgprGSUSumIdx, 6
.set sgprGSULog2BpeC, 8
.set sgprGSULog2BpeD, 9
.set sgprStaggerU, 10
.set sgprWGM, 11
.set sgprLoopCounterL, 12
.set sgprOrigLoopCounter, 13
.set sgprSrdD, 16
.set sgprSrdC, 20
.set sgprNumWorkGroups0, 14
.set sgprNumWorkGroups1, 15
.set sgprSizesFree, 24
.set sgprSizesSum, 27
.set sgprAddressA, 28
.set sgprAddressB, 30
.set sgprStridesA, 32
.set sgprStridesB, 34
.set sgprAlpha, 36
.set sgprBeta, 37
.set sgprAddressD, 38
.set sgprAddressC, 40
.set sgprStridesD, 42
.set sgprStridesC, 44
.set sgprGSU, 46

/* Size Assignments */
.set sgprSizeI, sgprSizesFree+0
.set sgprSizeJ, sgprSizesFree+1
.set sgprSizeK, sgprSizesFree+2
.set sgprSizeL, sgprSizesSum+0

/* Stride Assignments */
.set constStrideD0I, 1
.set sgprStrideD1J, sgprStridesD+0
.set sgprStrideDK, sgprStridesD+1
.set constStrideC0I, 1
.set sgprStrideC1J, sgprStridesC+0
.set sgprStrideCK, sgprStridesC+1
.set constStrideAL, 1
.set sgprStrideA0I, sgprStridesA+0
.set sgprStrideAK, sgprStridesA+1
.set constStrideB1J, 1
.set sgprStrideBL, sgprStridesB+0
.set sgprStrideBK, sgprStridesB+1

.set MT0, 32
.set MT1, 32
.set DepthU, 32
/* Number of elements to shift-left SRD */
.set SrdShiftLeftA, 1
.set SrdShiftLeftB, 1
/* 2GB limit - set offsets to -1 to exceed this and clamp */
.set BufferLimit, 0xffffffff
.set BufferOOB, 0xfffff000

/******************************************/
/* Bits 127:96 of SRD.                    */
/* hex: 0x20000                           */
/* dst_sel_x (3b): 0                      */
/* dst_sel_y (3b): 0                      */
/* dst_sel_z (3b): 0                      */
/* dst_sel_w (3b): 0                      */
/* num_format (3b): 0                     */
/* data_format (4b): 4                    */
/* user_vm_enable (1b): 0                 */
/* user_vm_mode (1b): 0                   */
/* index_stride (2b): 0                   */
/* add_tid_enable (1b): 0                 */
/* _unusedA (3b): 0                       */
/* nv (1b): 0                             */
/* _unusedB (2b): 0                       */
/* type (2b): 0                           */
/******************************************/
.set Srd127_96, 0x20000

/* Global Offset A */

/* Global Offset B */

/******************************************/
/* Allocate Resources                     */
/******************************************/

/* Load num of Gemms */
s_load_dword s20, s[sgprKernArgAddress:sgprKernArgAddress+1], 0

/* Load packed kernel args (StaggerU/GSU) */
s_load_dword s22, s[sgprKernArgAddress:sgprKernArgAddress+1], 4

/* Load WGM data */
s_load_dword s[sgprWGM], s[sgprKernArgAddress:sgprKernArgAddress+1], 8

/* Load num of WGs */
s_load_dword s23, s[sgprKernArgAddress:sgprKernArgAddress+1], 12
s_waitcnt lgkmcnt(0)                               // load args
s_lshr_b32 s21, s20, 0x1e                          // Get arg type
s_and_b32 s20, 0x3fffffff, s20                     // Get nums of gemm
s_cmp_eq_u32 s21, 3                                // Is kernel argType == 3
s_cbranch_scc1 label_Bypass_ArgType3_to_ArgType0_Instance1
s_cmp_eq_u32 s21, 0                                // Is kernel args
s_cbranch_scc0 label_HBMArgs
label_Bypass_ArgType3_to_ArgType0_Instance1:
s_add_u32 s[sgprKernArgAddress], s[sgprKernArgAddress], 0x10 // Shift common args
s_addc_u32 s[sgprKernArgAddress+1], s[sgprKernArgAddress+1], 0

/* Load Kernel Args */
s_load_dwordx16 s[24:39], s[sgprKernArgAddress:sgprKernArgAddress+1], 0 // 0
s_load_dwordx4 s[40:43], s[sgprKernArgAddress:sgprKernArgAddress+1], 64 // 64
s_load_dwordx2 s[44:45], s[sgprKernArgAddress:sgprKernArgAddress+1], 80 // 80
s_waitcnt lgkmcnt(0)                               // preload
s_branch label_LoadArgsEnd
label_HBMArgs:

/* Load address of kernel arguments */
s_load_dwordx2 s[sgprKernArgAddress:sgprKernArgAddress+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 16
s_waitcnt lgkmcnt(0)                               // wait for args to load
label_LoadArgsEnd:
s_branch label_common_kernel_entry

/* pad 35 snops to satisfy 0x100 code size for Preload Backward Compatibility Prologue */
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
s_nop 0
label_Preload_Offset_Start:
s_and_b32 s20, 0x3fffffff, s2                      // Get nums of gemm
s_lshr_b32 s21, s2, 0x1e                           // Get arg type
s_mov_b32 s22, s3                                  // Preload internal args
s_cmp_eq_u32 s21, 3                                // Is kernel argType == 3
s_cbranch_scc1 label_Bypass_ArgType3_to_ArgType0_Instance2
s_cmp_eq_u32 s21, 0                                // Is kernel args
s_cbranch_scc0 label_Preload_HBMArgs
label_Bypass_ArgType3_to_ArgType0_Instance2:
s_add_u32 s[sgprKernArgAddress], s[sgprKernArgAddress], 0x10 // Shift common args
s_addc_u32 s[sgprKernArgAddress+1], s[sgprKernArgAddress+1], 0

/* Load Kernel Args */
s_load_dword s31, s[sgprKernArgAddress:sgprKernArgAddress+1], 28 // 28
s_load_dwordx8 s[32:39], s[sgprKernArgAddress:sgprKernArgAddress+1], 32 // 32
s_load_dwordx4 s[40:43], s[sgprKernArgAddress:sgprKernArgAddress+1], 64 // 64
s_load_dwordx2 s[44:45], s[sgprKernArgAddress:sgprKernArgAddress+1], 80 // 80
s_mov_b64 s[24:25], s[6:7]                         // move preload data to correct sgpr
s_mov_b64 s[26:27], s[8:9]                         // move preload data to correct sgpr
s_mov_b64 s[28:29], s[10:11]                       // move preload data to correct sgpr
s_mov_b32 s30, s12                                 // move preload data to correct sgpr
s_branch label_Preload_LoadArgsEnd
label_Preload_HBMArgs:
s_mov_b64 s[sgprKernArgAddress:sgprKernArgAddress+1], s[6:7] // Load address of kernel arguments
label_Preload_LoadArgsEnd:
s_mov_b32 s[sgprWGM], s4                           // Preload internal args2
s_mov_b32 s23, s5                                  // Load num of WGs
label_common_kernel_entry:  /// for both preload/non-preload common code
s_mov_b32 s[sgprWorkGroup0+0], s13                 // restore workgroup id
s_mov_b32 s[sgprWorkGroup0+1], s14                 // restore workgroup id
s_mov_b32 s[sgprWorkGroup0+2], s15                 // restore workgroup id
s_and_b32 s[sgprStaggerU], s22, 0xffff0000         // Restore StaggerU related vars
s_lshr_b32 s[sgprStaggerU], s[sgprStaggerU], 0x10
s_and_b32 s[sgprGSU], s22, 0xffff                  // Restore GSUConfig and GSU
s_mov_b32 s[sgprArgType], s21
s_setprio 3                                        // optimization store
s_mov_b32 m0, 0x3180                               // LDS clamp at 12672 bytes
v_mov_b32 v[vgprSerial], v0                        // thread serial id

/* remap workgroup to XCCs */
s_lshr_b32 s52, s[sgprWGM], 0x10                   // Get WGMXCC
s_ff1_i32_b32 s52, s52                             // Get log(WGMXCC)
s_lshr_b32 s53, s[sgprWGM], 0x16                   // Get CU_Count
/* remap WGs if WGMXCC > 1 ( log(WGMXCC) > 0 ) */
s_cmp_gt_i32 s52, 0
s_cbranch_scc0 label_skip_WGMXCC
/* only remap WGs in the range */
s_lshr_b32 s49, s23, s52
s_lshl_b32 s49, s49, s52
s_cmp_ge_u32 s[sgprWorkGroup0], s49
s_cbranch_scc1 label_skip_WGMXCC
s_cmp_eq_u32 s53, 0                                // CU_Count == 0 ?
s_cbranch_scc0 label_XCCG_nonzero
s_lshr_b32 s49, s[sgprWorkGroup0], s52
s_bfm_b32 s50, s52, 0
s_and_b32 s50, s[sgprWorkGroup0], s50
s_lshr_b32 s51, s23, s52
s_mul_i32 s50, s50, s51
s_add_u32 s[sgprWorkGroup0], s49, s50
s_branch label_skip_WGMXCC
label_XCCG_nonzero:
/* temp0 = (wg//CU_Count)*CU_Count */
v_cvt_f64_u32 v[12:13], s53                        // s49 = s[sgprWorkGroup0] / s53
v_rcp_f64 v[12:13], v[12:13]                       // s49 = s[sgprWorkGroup0] / s53
v_cvt_f64_u32 v[14:15], s[sgprWorkGroup0]          // s49 = s[sgprWorkGroup0] / s53
v_mul_f64 v[12:13], v[12:13], v[14:15]             // s49 = s[sgprWorkGroup0] / s53
v_cvt_u32_f64 v12, v[12:13]                        // s49 = s[sgprWorkGroup0] / s53
v_mul_lo_u32 v13, v12, s53                         // s49 = s[sgprWorkGroup0] / s53
v_sub_u32 v14, s[sgprWorkGroup0], v13              // s49 = s[sgprWorkGroup0] / s53
v_cmpx_ge_u32 exec, v14, s53                       // s49 = s[sgprWorkGroup0] / s53
v_add_u32 v12, v12, 1                              // s49 = s[sgprWorkGroup0] / s53
s_mov_b64 exec, -1                                 // Reset exec
v_mul_lo_u32 v13, v12, s53                         // s49 = s[sgprWorkGroup0] / s53
v_sub_u32 v14, s[sgprWorkGroup0], v13              // s49 = s[sgprWorkGroup0] / s53
v_readfirstlane_b32 s49, v12                       // quotient
v_readfirstlane_b32 s50, v14                       // remainder
s_mul_i32 s49, s49, s53
/* temp1 = (wg%CU_Count)//WGMXCC */
s_lshr_b32 s50, s50, s52
/* temp0 = temp0 + temp1 */
s_add_u32 s49, s49, s50
/* temp1 = (wg%WGMXCC) * ((WGs - (WGs//CU_Count) * CU_Count) if (wg > (WGs//CU_Count) * CU_Count) else CU_Count)//WGMXCC */
v_cvt_f64_u32 v[12:13], s53                        // s50 = s23 / s53
v_rcp_f64 v[12:13], v[12:13]                       // s50 = s23 / s53
v_cvt_f64_u32 v[14:15], s23                        // s50 = s23 / s53
v_mul_f64 v[12:13], v[12:13], v[14:15]             // s50 = s23 / s53
v_cvt_u32_f64 v12, v[12:13]                        // s50 = s23 / s53
v_mul_lo_u32 v13, v12, s53                         // s50 = s23 / s53
v_sub_u32 v14, s23, v13                            // s50 = s23 / s53
v_cmpx_ge_u32 exec, v14, s53                       // s50 = s23 / s53
v_add_u32 v12, v12, 1                              // s50 = s23 / s53
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s50, v12                       // quotient
s_mul_i32 s50, s50, s53
s_sub_u32 s51, s23, s50
s_cmp_gt_u32 s[sgprWorkGroup0], s50
s_cselect_b32 s50, s51, s53
s_lshr_b32 s50, s50, s52
s_bfm_b32 s51, s52, 0
s_and_b32 s51, s[sgprWorkGroup0], s51
s_mul_i32 s50, s50, s51
/* WorkGroup0 = temp0 + temp1 */
s_add_u32 s[sgprWorkGroup0], s49, s50
label_skip_WGMXCC:  /// skip WGMXCC if no enough WGs to remap
s_cmp_eq_u32 s21, 3
s_cbranch_scc1 label_ArgType3_Routed_To_ArgType0
s_cmp_eq_u32 s21, 0
s_cbranch_scc0 label_MultiGemm
label_ArgType3_Routed_To_ArgType0:
/* init: add vgpr [6...24) to pool */
/* init: add vgpr [0...0) to pool */
/* init: add agpr [0...4) to pool */

/******************************************/
/* Local Read Addresses                   */
/******************************************/

/* local read addresses: tile assignments a/b */
/* lr0I */
v_and_b32 v7, 63, v[vgprSerial]                    // 0. thread id in wave: wtid = tid % wavelength(64)
v_and_b32 v6, 15, v7                               // 1. N offset: nIdx = wtid % MI_N(16)
v_lshlrev_b32 v6, 5, v6                            // 1. N offset: nOffset = nIdx * nStride(32)
/* Skip. 2. block offset: bnOffset = 0 when num1DBlocks = 1 */
                                                   // 4. apply VectorWidth: bnOffset = bnOffset * vw(1) (multiplier is 1, do nothing)
v_lshrrev_b32 v7, 4, v7                            // 5. K offset: kIdx = wtid / (MIN(16) * MIBB(1))
v_lshl_add_u32 v6, v7, 2, v6                       // 5. K offset: lrKOffset = kIdx * mStride(4); 6. offset in wave: lrOffset = bnOffset + lrKOffset
v_lshrrev_b32 v10, 6, v[vgprSerial]                // 7. wave offset in N dimen: wtid = tid / dividedForWaveId(64)
v_and_b32 v10, 1, v10                              // 7. wave offset in M dimen: wtid0 = wtid / num1DWaves(2)
v_lshl_add_u32 v6, v10, 9, v6                      // 7. wave offset in M dimen: wOffset = wtid0 * W0Stride(512); 7. final local read offset: flrOffset = lrOffset + WOffset
/* lr1J */
v_and_b32 v8, 63, v[vgprSerial]                    // 0. thread id in wave: wtid = tid % wavelength(64)
v_and_b32 v7, 15, v8                               // 1. N offset: nIdx = wtid % MI_N(16)
                                                   // 1. N offset: nOffset = nIdx * nStride(1) (multiplier is 1, do nothing)
/* Skip. 2. block offset: bnOffset = 0 when num1DBlocks = 1 */
                                                   // 4. apply VectorWidth: bnOffset = bnOffset * vw(1) (multiplier is 1, do nothing)
v_lshrrev_b32 v8, 4, v8                            // 5. K offset: kIdx = wtid / (MIN(16) * MIBB(1))
v_lshl_add_u32 v7, v8, 7, v7                       // 5. K offset: lrKOffset = kIdx * mStride(128); 6. offset in wave: lrOffset = bnOffset + lrKOffset
v_lshrrev_b32 v9, 7, v[vgprSerial]                 // 7. wave offset in N dimen: wtid = tid / dividedForWaveId(128)
v_and_b32 v9, 1, v9                                // 7. wave offset in M dimen: wtid0 = wtid / num1DWaves(2)
v_lshl_add_u32 v7, v9, 4, v7                       // 7. wave offset in M dimen: wOffset = wtid0 * W0Stride(16); 7. final local read offset: flrOffset = lrOffset + WOffset

/* local read addresses: final offsets a */
v_lshrrev_b32 v8, 6, v[vgprSerial]                 // 8 = Serial / 64
v_lshrrev_b32 v8, 2, v8                            // LSU offset: Get LSU wave_id
s_mov_b32 s16, 32                                  // LSU offset: stride = lsuStride(32) when umlds==True
v_mul_lo_u32 v8, s16, v8                           // LSU offset: lsuoffset = wave_id*lsuStride*(MT0+PAD)
v_add_u32 v[vgprLocalReadAddrA], v8, v6            // Final Offset: offset = (lro0+lsuoffset)*bpeDS
v_lshlrev_b32 v[vgprLocalReadAddrA], 1, v[vgprLocalReadAddrA] //  (multiple bpe)
v_lshrrev_b32 v9, 7, v[vgprLocalReadAddrA]         // Final Offset: padding 8 per block 128
v_lshl_add_u32 v[vgprLocalReadAddrA], v9, 3, v[vgprLocalReadAddrA] // Final Offset: padding 8 per block 128

/* local read addresses: final offsets b */
v_lshrrev_b32 v6, 6, v[vgprSerial]                 // 6 = Serial / 64
v_lshrrev_b32 v6, 2, v6                            // LSU offset: Get LSU wave_id
s_mov_b32 s16, 1024                                // LSU offset: stride = lsuStride(32)*(MT1(32) + PAD1(0))
v_mul_lo_u32 v6, s16, v6                           // LSU offset: lsuoffset = wave_id*lsuStride*(MT1+PAD)
v_add_u32 v[vgprLocalReadAddrB], v6, v7            // Final Offset: offset = (lro1+lsuoffset)*bpeDS
v_lshlrev_b32 v[vgprLocalReadAddrB], 1, v[vgprLocalReadAddrB] //  (multiple bpe)
v_lshrrev_b32 v8, 8, v[vgprLocalReadAddrB]         // Final Offset: padding 32 per block 256
v_lshl_add_u32 v[vgprLocalReadAddrB], v8, 5, v[vgprLocalReadAddrB] // Final Offset: padding 32 per block 256

/* local read addresses: declare addresses a */

/* local read addresses: declare addresses b */
v_add_co_u32 v[vgprLocalReadAddrB+0], vcc, 0x880, v[vgprLocalReadAddrB+0] //  += LdsOffsetB (lower)

/******************************************/
/* Local Write Addresses                  */
/******************************************/
/* LVCA = 32 */
/* v7 = A-unroll = serial%LVCA */
v_lshrrev_b32 v6, 5, v[vgprSerial]                 // 6 = Serial / 32
v_and_b32 v7, 31, v[vgprSerial]                    // 7 = Serial % 32
v_mov_b32 v10, v7                                  // copy for GlobalSplitU
/* LVCB = 32 */
/* v9 = B-unroll = serial/LVCB */
v_lshrrev_b32 v9, 5, v[vgprSerial]                 // 9 = Serial / 32
v_and_b32 v8, 31, v[vgprSerial]                    // 8 = Serial % 32
v_mov_b32 v11, v9                                  // copy for GlobalSplitU
/* lwaUnrollAssignmentA = v10 */
/* lwaUnrollAssignmentB = v11 */

/* local write addresses: first offset a */
v_mul_u32_u24 v[vgprLocalWriteAddrA], 0x20, v6     // lwAL**(DepthU_Compute + PAD)
v_add_u32 v[vgprLocalWriteAddrA], v10, v[vgprLocalWriteAddrA] // lwFOA = (lwAA + lwAL*(DepthU+PAD))
v_lshlrev_b32 v[vgprLocalWriteAddrA], 1, v[vgprLocalWriteAddrA] //  (multiple bpe)
v_lshrrev_b32 v12, 7, v[vgprLocalWriteAddrA]       // padding 8 per block 128
v_lshl_add_u32 v[vgprLocalWriteAddrA], v12, 3, v[vgprLocalWriteAddrA] // padding 8 per block 128

/* local write addresses: first offset b */
v_mul_u32_u24 v[vgprLocalWriteAddrB], 0x20, v11    // lwBL**(MTB + PAD)
v_add_u32 v[vgprLocalWriteAddrB], v8, v[vgprLocalWriteAddrB] // lwFOB = (lwBB + lwBL*(MT1J+PAD))
v_lshlrev_b32 v[vgprLocalWriteAddrB], 1, v[vgprLocalWriteAddrB] //  (multiple bpe)
v_lshrrev_b32 v12, 8, v[vgprLocalWriteAddrB]       // padding 32 per block 256
v_lshl_add_u32 v[vgprLocalWriteAddrB], v12, 5, v[vgprLocalWriteAddrB] // padding 32 per block 256
v_add_co_u32 v[vgprLocalWriteAddrB], vcc, 0x880, v[vgprLocalWriteAddrB] // lwFOB = lw1J + lwL*MT1J + LDS_OFFSET_B=2176
s_lshr_b32 s[sgprNumWorkGroups0], s[sgprSizesFree+0], 5 // s[sgprNumWorkGroups0] = s[sgprSizesFree+0] / 32
s_and_b32 s16, 31, s[sgprSizesFree+0]              // s16 = s[sgprSizesFree+0] % 32
s_cmp_gt_u32 s16, 0                                // Check if remainder > 0
s_addc_u32 s[sgprNumWorkGroups0], s[sgprNumWorkGroups0], 0 // Increment if remainder > 0
s_lshr_b32 s[sgprNumWorkGroups1], s[sgprSizesFree+1], 5 // s[sgprNumWorkGroups1] = s[sgprSizesFree+1] / 32
s_and_b32 s16, 31, s[sgprSizesFree+1]              // s16 = s[sgprSizesFree+1] % 32
s_cmp_gt_u32 s16, 0                                // Check if remainder > 0
s_addc_u32 s[sgprNumWorkGroups1], s[sgprNumWorkGroups1], 0 // Increment if remainder > 0
s_waitcnt lgkmcnt(0)                               // wait for 60/0 bytes of kern args over preload

/* remap wg from 1D(idxWG012) to 3D(wg2,wg1,wg0) */
/* wg2 = idxWG012 * smallMagicNumber(1/(numWG0*numWG1)) */
s_mul_i32 s16, s[sgprNumWorkGroups0], s[sgprNumWorkGroups1]
s_and_b32 s17, s[sgprGSU], 0xfff                   // Restore GSU
s_mul_i32 s16, s16, s17
v_cvt_f32_u32 v12, s16                             // s16 = s[sgprWorkGroup0] / s16
v_rcp_iflag_f32 v12, v12                           // s16 = s[sgprWorkGroup0] / s16
v_mov_b32 v13, 0x4f7ffffe                          // 2^32 - 512
v_mul_f32 v12, v13, v12                            // 2^32 / divisor
v_cvt_u32_f32 v12, v12                             // s16 = s[sgprWorkGroup0] / s16
v_mul_lo_u32 v13, v12, s16                         // refine 2^32 / divisor
v_sub_u32 v13, 0, v13                              // refine 2^32 / divisor
v_mul_hi_u32 v13, v12, v13                         // refine 2^32 / divisor
v_add_u32 v12, v12, v13                            // refine 2^32 / divisor
v_mul_hi_u32 v12, s[sgprWorkGroup0], v12           // s16 = s[sgprWorkGroup0] / s16
v_mul_lo_u32 v13, v12, s16                         // s16 = s[sgprWorkGroup0] / s16
v_sub_u32 v13, s[sgprWorkGroup0], v13              // s16 = s[sgprWorkGroup0] / s16
v_cmpx_ge_u32 exec, v13, s16                       // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s16                            // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v13, s16                       // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s16                            // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s16, v12                       // quotient
s_mov_b32 s[sgprWorkGroup2], s16
/* idxWG01 = idxWG012 - wg2 * numWG0 * numWG1 */
s_mul_i32 s16, s[sgprNumWorkGroups1], s[sgprNumWorkGroups0]
s_mul_i32 s16, s16, s[sgprWorkGroup2]
s_mul_i32 s16, s16, s17
s_sub_u32 s[sgprWorkGroup0], s[sgprWorkGroup0], s16
/* wg1 = idxWG01 * smallMagicNumber(1/numWG0) */
v_cvt_f32_u32 v12, s[sgprNumWorkGroups0]           // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_rcp_iflag_f32 v12, v12                           // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_mov_b32 v13, 0x4f7ffffe                          // 2^32 - 512
v_mul_f32 v12, v13, v12                            // 2^32 / divisor
v_cvt_u32_f32 v12, v12                             // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_mul_lo_u32 v13, v12, s[sgprNumWorkGroups0]       // refine 2^32 / divisor
v_sub_u32 v13, 0, v13                              // refine 2^32 / divisor
v_mul_hi_u32 v13, v12, v13                         // refine 2^32 / divisor
v_add_u32 v12, v12, v13                            // refine 2^32 / divisor
v_mul_hi_u32 v12, s[sgprWorkGroup0], v12           // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_mul_lo_u32 v13, v12, s[sgprNumWorkGroups0]       // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_sub_u32 v13, s[sgprWorkGroup0], v13              // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_cmpx_ge_u32 exec, v13, s[sgprNumWorkGroups0]     // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprNumWorkGroups0]          // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v13, s[sgprNumWorkGroups0]     // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprNumWorkGroups0]          // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s16, v12                       // quotient
s_mov_b32 s[sgprWorkGroup1], s16
/* wg0 = idxWG01 - wg1 * numWG0 */
s_mul_i32 s16, s[sgprWorkGroup1], s[sgprNumWorkGroups0]
s_sub_u32 s[sgprWorkGroup0], s[sgprWorkGroup0], s16
s_branch label_MultiGemmEnd
label_MultiGemm:

/* Check if custom structure pointer is null */
s_and_b32 s16, s[sgprArgType], 0xff                // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s16, 2                                // ArgType == 2 ?
s_cbranch_scc1 label_IsExternalValid               // branch if ArgType == 2
s_mov_b32 s15, 124                                 // KernArgAddressOffset
s_mul_i32 s54, s20, 4
s_mov_b64 s[48:49], s[sgprKernArgAddress:sgprKernArgAddress+1]
s_branch label_IsExternalValidEnd
label_IsExternalValid:
s_mov_b32 s15, 228
s_mov_b32 s54, 0
s_mov_b64 s[48:49], s[sgprKernArgAddress:sgprKernArgAddress+1]
label_IsExternalValidEnd:
s_cmpk_eq_u32 s20, 1                               // if gemm_count is 1?
s_cbranch_scc1 label_GG_WaveSearch_OneGemm         // one gemm: the scalar path below

/* Grouped Gemm:: wave-parallel search, 64 gemms per chunk, 5 chunks per load */
s_waitcnt lgkmcnt(0)
v_and_b32 v48, 63, v[vgprSerial]                   // lane id
s_mov_b32 s14, 0                                   // first gemm of the load
s_mov_b32 s55, 0                                   // tiles before the chunk
label_GG_WaveSearch_Loop:
v_add_u32 v49, s14, v48                            // gemm index
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_cndmask_b32 v49, 0, v49, s[50:51]                // out-of-range lanes read gemm 0
v_mul_lo_u32 v49, v49, s15                         // gemm index * arg stride
v_add_u32 v49, s54, v49                            // + offset of the first gemm
global_load_dwordx4 v[28:31], v49, s[48:49]        // chunk 0: load M, N, B, K
s_add_u32 s52, s14, 64
s_cmp_ge_u32 s52, s20                              // chunk 1 past the last gemm?
s_cbranch_scc1 label_GG_WaveSearch_LoadsDone
v_add_u32 v49, s14, v48                            // gemm index
v_add_u32 v49, 64, v49
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_cndmask_b32 v49, 0, v49, s[50:51]                // out-of-range lanes read gemm 0
v_mul_lo_u32 v49, v49, s15                         // gemm index * arg stride
v_add_u32 v49, s54, v49                            // + offset of the first gemm
global_load_dwordx4 v[32:35], v49, s[48:49]        // chunk 1: load M, N, B, K
s_add_u32 s52, s14, 128
s_cmp_ge_u32 s52, s20                              // chunk 2 past the last gemm?
s_cbranch_scc1 label_GG_WaveSearch_LoadsDone
v_add_u32 v49, s14, v48                            // gemm index
v_add_u32 v49, 128, v49
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_cndmask_b32 v49, 0, v49, s[50:51]                // out-of-range lanes read gemm 0
v_mul_lo_u32 v49, v49, s15                         // gemm index * arg stride
v_add_u32 v49, s54, v49                            // + offset of the first gemm
global_load_dwordx4 v[36:39], v49, s[48:49]        // chunk 2: load M, N, B, K
s_add_u32 s52, s14, 192
s_cmp_ge_u32 s52, s20                              // chunk 3 past the last gemm?
s_cbranch_scc1 label_GG_WaveSearch_LoadsDone
v_add_u32 v49, s14, v48                            // gemm index
v_add_u32 v49, 192, v49
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_cndmask_b32 v49, 0, v49, s[50:51]                // out-of-range lanes read gemm 0
v_mul_lo_u32 v49, v49, s15                         // gemm index * arg stride
v_add_u32 v49, s54, v49                            // + offset of the first gemm
global_load_dwordx4 v[40:43], v49, s[48:49]        // chunk 3: load M, N, B, K
s_add_u32 s52, s14, 256
s_cmp_ge_u32 s52, s20                              // chunk 4 past the last gemm?
s_cbranch_scc1 label_GG_WaveSearch_LoadsDone
v_add_u32 v49, s14, v48                            // gemm index
v_add_u32 v49, 256, v49
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_cndmask_b32 v49, 0, v49, s[50:51]                // out-of-range lanes read gemm 0
v_mul_lo_u32 v49, v49, s15                         // gemm index * arg stride
v_add_u32 v49, s54, v49                            // + offset of the first gemm
global_load_dwordx4 v[44:47], v49, s[48:49]        // chunk 4: load M, N, B, K
label_GG_WaveSearch_LoadsDone:
s_waitcnt vmcnt(0)
/* chunk 0 */
v_add_u32 v49, s14, v48                            // gemm index
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_lshrrev_b32 v50, 5, v28
v_and_b32 v52, 31, v28
v_cmp_lt_u32 vcc, 0, v52
v_addc_co_u32 v50, vcc, v50, 0, vcc                // ceil(size / MT)
v_lshrrev_b32 v52, 5, v29
v_and_b32 v49, 31, v29
v_cmp_lt_u32 vcc, 0, v49
v_addc_co_u32 v52, vcc, v52, 0, vcc                // ceil(size / MT)
v_mul_lo_u32 v50, v50, v52
v_mul_lo_u32 v50, v50, v30                         // * batch
s_and_b32 s52, s[sgprGSU], 0xfff                   // Restore GSU
v_mul_lo_u32 v50, v50, s52                         // * GSU
v_cndmask_b32 v50, 0, v50, s[50:51]                // out-of-range lanes own no tiles
/* inclusive scan within each row of 16 lanes */
v_mov_b32 v51, v50
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:1 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:2 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:4 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:8 bound_ctrl:0
v_add_u32 v51, v51, v52
s_nop 1
v_readlane_b32 s24, v51, 15                        // row 0 total
v_readlane_b32 s25, v51, 31                        // row 1 total
v_readlane_b32 s26, v51, 47                        // row 2 total
v_readlane_b32 s27, v51, 63                        // row 3 total
s_nop 4
s_add_u32 s24, s24, s55
s_add_u32 s25, s25, s24                            // tiles through row 1
s_add_u32 s26, s26, s25                            // tiles through row 2
s_add_u32 s27, s27, s26                            // tiles through row 3
v_mov_b32 v49, s55                                 // tiles before this lane's row
v_mov_b32 v52, s24
v_cmp_lt_u32 s[50:51], 15, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s25
v_cmp_lt_u32 s[50:51], 31, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s26
v_cmp_lt_u32 s[50:51], 47, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_add_u32 v51, v51, v49                            // inclusive tile prefix
v_cmp_lt_u32 s[50:51], s[sgprWorkGroup0], v51      // wg < prefix
s_or_b32 s52, s50, s51
s_cbranch_scc1 label_GG_WaveSearch_Hit0
s_mov_b32 s55, s27
s_add_u32 s52, s14, 64
s_cmp_ge_u32 s52, s20                              // last chunk?
s_cbranch_scc1 label_GG_WaveSearch_Last0
/* chunk 1 */
v_add_u32 v49, s14, v48                            // gemm index
v_add_u32 v49, 64, v49
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_lshrrev_b32 v50, 5, v32
v_and_b32 v52, 31, v32
v_cmp_lt_u32 vcc, 0, v52
v_addc_co_u32 v50, vcc, v50, 0, vcc                // ceil(size / MT)
v_lshrrev_b32 v52, 5, v33
v_and_b32 v49, 31, v33
v_cmp_lt_u32 vcc, 0, v49
v_addc_co_u32 v52, vcc, v52, 0, vcc                // ceil(size / MT)
v_mul_lo_u32 v50, v50, v52
v_mul_lo_u32 v50, v50, v34                         // * batch
s_and_b32 s52, s[sgprGSU], 0xfff                   // Restore GSU
v_mul_lo_u32 v50, v50, s52                         // * GSU
v_cndmask_b32 v50, 0, v50, s[50:51]                // out-of-range lanes own no tiles
/* inclusive scan within each row of 16 lanes */
v_mov_b32 v51, v50
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:1 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:2 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:4 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:8 bound_ctrl:0
v_add_u32 v51, v51, v52
s_nop 1
v_readlane_b32 s24, v51, 15                        // row 0 total
v_readlane_b32 s25, v51, 31                        // row 1 total
v_readlane_b32 s26, v51, 47                        // row 2 total
v_readlane_b32 s27, v51, 63                        // row 3 total
s_nop 4
s_add_u32 s24, s24, s55
s_add_u32 s25, s25, s24                            // tiles through row 1
s_add_u32 s26, s26, s25                            // tiles through row 2
s_add_u32 s27, s27, s26                            // tiles through row 3
v_mov_b32 v49, s55                                 // tiles before this lane's row
v_mov_b32 v52, s24
v_cmp_lt_u32 s[50:51], 15, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s25
v_cmp_lt_u32 s[50:51], 31, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s26
v_cmp_lt_u32 s[50:51], 47, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_add_u32 v51, v51, v49                            // inclusive tile prefix
v_cmp_lt_u32 s[50:51], s[sgprWorkGroup0], v51      // wg < prefix
s_or_b32 s52, s50, s51
s_cbranch_scc1 label_GG_WaveSearch_Hit1
s_mov_b32 s55, s27
s_add_u32 s52, s14, 128
s_cmp_ge_u32 s52, s20                              // last chunk?
s_cbranch_scc1 label_GG_WaveSearch_Last1
/* chunk 2 */
v_add_u32 v49, s14, v48                            // gemm index
v_add_u32 v49, 128, v49
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_lshrrev_b32 v50, 5, v36
v_and_b32 v52, 31, v36
v_cmp_lt_u32 vcc, 0, v52
v_addc_co_u32 v50, vcc, v50, 0, vcc                // ceil(size / MT)
v_lshrrev_b32 v52, 5, v37
v_and_b32 v49, 31, v37
v_cmp_lt_u32 vcc, 0, v49
v_addc_co_u32 v52, vcc, v52, 0, vcc                // ceil(size / MT)
v_mul_lo_u32 v50, v50, v52
v_mul_lo_u32 v50, v50, v38                         // * batch
s_and_b32 s52, s[sgprGSU], 0xfff                   // Restore GSU
v_mul_lo_u32 v50, v50, s52                         // * GSU
v_cndmask_b32 v50, 0, v50, s[50:51]                // out-of-range lanes own no tiles
/* inclusive scan within each row of 16 lanes */
v_mov_b32 v51, v50
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:1 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:2 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:4 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:8 bound_ctrl:0
v_add_u32 v51, v51, v52
s_nop 1
v_readlane_b32 s24, v51, 15                        // row 0 total
v_readlane_b32 s25, v51, 31                        // row 1 total
v_readlane_b32 s26, v51, 47                        // row 2 total
v_readlane_b32 s27, v51, 63                        // row 3 total
s_nop 4
s_add_u32 s24, s24, s55
s_add_u32 s25, s25, s24                            // tiles through row 1
s_add_u32 s26, s26, s25                            // tiles through row 2
s_add_u32 s27, s27, s26                            // tiles through row 3
v_mov_b32 v49, s55                                 // tiles before this lane's row
v_mov_b32 v52, s24
v_cmp_lt_u32 s[50:51], 15, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s25
v_cmp_lt_u32 s[50:51], 31, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s26
v_cmp_lt_u32 s[50:51], 47, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_add_u32 v51, v51, v49                            // inclusive tile prefix
v_cmp_lt_u32 s[50:51], s[sgprWorkGroup0], v51      // wg < prefix
s_or_b32 s52, s50, s51
s_cbranch_scc1 label_GG_WaveSearch_Hit2
s_mov_b32 s55, s27
s_add_u32 s52, s14, 192
s_cmp_ge_u32 s52, s20                              // last chunk?
s_cbranch_scc1 label_GG_WaveSearch_Last2
/* chunk 3 */
v_add_u32 v49, s14, v48                            // gemm index
v_add_u32 v49, 192, v49
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_lshrrev_b32 v50, 5, v40
v_and_b32 v52, 31, v40
v_cmp_lt_u32 vcc, 0, v52
v_addc_co_u32 v50, vcc, v50, 0, vcc                // ceil(size / MT)
v_lshrrev_b32 v52, 5, v41
v_and_b32 v49, 31, v41
v_cmp_lt_u32 vcc, 0, v49
v_addc_co_u32 v52, vcc, v52, 0, vcc                // ceil(size / MT)
v_mul_lo_u32 v50, v50, v52
v_mul_lo_u32 v50, v50, v42                         // * batch
s_and_b32 s52, s[sgprGSU], 0xfff                   // Restore GSU
v_mul_lo_u32 v50, v50, s52                         // * GSU
v_cndmask_b32 v50, 0, v50, s[50:51]                // out-of-range lanes own no tiles
/* inclusive scan within each row of 16 lanes */
v_mov_b32 v51, v50
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:1 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:2 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:4 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:8 bound_ctrl:0
v_add_u32 v51, v51, v52
s_nop 1
v_readlane_b32 s24, v51, 15                        // row 0 total
v_readlane_b32 s25, v51, 31                        // row 1 total
v_readlane_b32 s26, v51, 47                        // row 2 total
v_readlane_b32 s27, v51, 63                        // row 3 total
s_nop 4
s_add_u32 s24, s24, s55
s_add_u32 s25, s25, s24                            // tiles through row 1
s_add_u32 s26, s26, s25                            // tiles through row 2
s_add_u32 s27, s27, s26                            // tiles through row 3
v_mov_b32 v49, s55                                 // tiles before this lane's row
v_mov_b32 v52, s24
v_cmp_lt_u32 s[50:51], 15, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s25
v_cmp_lt_u32 s[50:51], 31, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s26
v_cmp_lt_u32 s[50:51], 47, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_add_u32 v51, v51, v49                            // inclusive tile prefix
v_cmp_lt_u32 s[50:51], s[sgprWorkGroup0], v51      // wg < prefix
s_or_b32 s52, s50, s51
s_cbranch_scc1 label_GG_WaveSearch_Hit3
s_mov_b32 s55, s27
s_add_u32 s52, s14, 256
s_cmp_ge_u32 s52, s20                              // last chunk?
s_cbranch_scc1 label_GG_WaveSearch_Last3
/* chunk 4 */
v_add_u32 v49, s14, v48                            // gemm index
v_add_u32 v49, 256, v49
v_cmp_gt_u32 s[50:51], s20, v49                    // index < gemm count
v_lshrrev_b32 v50, 5, v44
v_and_b32 v52, 31, v44
v_cmp_lt_u32 vcc, 0, v52
v_addc_co_u32 v50, vcc, v50, 0, vcc                // ceil(size / MT)
v_lshrrev_b32 v52, 5, v45
v_and_b32 v49, 31, v45
v_cmp_lt_u32 vcc, 0, v49
v_addc_co_u32 v52, vcc, v52, 0, vcc                // ceil(size / MT)
v_mul_lo_u32 v50, v50, v52
v_mul_lo_u32 v50, v50, v46                         // * batch
s_and_b32 s52, s[sgprGSU], 0xfff                   // Restore GSU
v_mul_lo_u32 v50, v50, s52                         // * GSU
v_cndmask_b32 v50, 0, v50, s[50:51]                // out-of-range lanes own no tiles
/* inclusive scan within each row of 16 lanes */
v_mov_b32 v51, v50
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:1 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:2 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:4 bound_ctrl:0
v_add_u32 v51, v51, v52
v_mov_b32 v52, 0
s_nop 1                                            // VALU write -> DPP read
v_mov_b32 v52, v51 row_shr:8 bound_ctrl:0
v_add_u32 v51, v51, v52
s_nop 1
v_readlane_b32 s24, v51, 15                        // row 0 total
v_readlane_b32 s25, v51, 31                        // row 1 total
v_readlane_b32 s26, v51, 47                        // row 2 total
v_readlane_b32 s27, v51, 63                        // row 3 total
s_nop 4
s_add_u32 s24, s24, s55
s_add_u32 s25, s25, s24                            // tiles through row 1
s_add_u32 s26, s26, s25                            // tiles through row 2
s_add_u32 s27, s27, s26                            // tiles through row 3
v_mov_b32 v49, s55                                 // tiles before this lane's row
v_mov_b32 v52, s24
v_cmp_lt_u32 s[50:51], 15, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s25
v_cmp_lt_u32 s[50:51], 31, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_mov_b32 v52, s26
v_cmp_lt_u32 s[50:51], 47, v48
v_cndmask_b32 v49, v49, v52, s[50:51]
v_add_u32 v51, v51, v49                            // inclusive tile prefix
v_cmp_lt_u32 s[50:51], s[sgprWorkGroup0], v51      // wg < prefix
s_or_b32 s52, s50, s51
s_cbranch_scc1 label_GG_WaveSearch_Hit4
s_mov_b32 s55, s27
s_add_u32 s52, s14, 320
s_cmp_ge_u32 s52, s20                              // last chunk?
s_cbranch_scc1 label_GG_WaveSearch_Last4
s_add_u32 s14, s14, 320
s_branch label_GG_WaveSearch_Loop
label_GG_WaveSearch_Last0:
s_endpgm                                           // past the last tile of every gemm: no work
label_GG_WaveSearch_Hit0:
s_ff1_i32_b32 s52, s51                             // ff1(cmp_hi)
s_add_u32 s52, s52, 32
s_ff1_i32_b32 s53, s50                             // ff1(cmp_lo)
s_cmp_eq_i32 s53, -1
s_cselect_b32 s53, s52, s53
label_GG_WaveSearch_Select0:
v_readlane_b32 s24, v28, s53
v_readlane_b32 s25, v29, s53
v_readlane_b32 s26, v30, s53
v_readlane_b32 s27, v31, s53
v_readlane_b32 s52, v50, s53                       // tiles of the gemm
v_readlane_b32 s55, v51, s53                       // inclusive tile prefix
s_add_u32 s14, s14, s53
s_add_u32 s14, s14, 1                              // gemm index + 1
s_nop 4
s_branch label_FOUND
label_GG_WaveSearch_Last1:
s_endpgm                                           // past the last tile of every gemm: no work
label_GG_WaveSearch_Hit1:
s_ff1_i32_b32 s52, s51                             // ff1(cmp_hi)
s_add_u32 s52, s52, 32
s_ff1_i32_b32 s53, s50                             // ff1(cmp_lo)
s_cmp_eq_i32 s53, -1
s_cselect_b32 s53, s52, s53
label_GG_WaveSearch_Select1:
v_readlane_b32 s24, v32, s53
v_readlane_b32 s25, v33, s53
v_readlane_b32 s26, v34, s53
v_readlane_b32 s27, v35, s53
v_readlane_b32 s52, v50, s53                       // tiles of the gemm
v_readlane_b32 s55, v51, s53                       // inclusive tile prefix
s_add_u32 s14, s14, s53
s_add_u32 s14, s14, 65                             // gemm index + 1
s_nop 4
s_branch label_FOUND
label_GG_WaveSearch_Last2:
s_endpgm                                           // past the last tile of every gemm: no work
label_GG_WaveSearch_Hit2:
s_ff1_i32_b32 s52, s51                             // ff1(cmp_hi)
s_add_u32 s52, s52, 32
s_ff1_i32_b32 s53, s50                             // ff1(cmp_lo)
s_cmp_eq_i32 s53, -1
s_cselect_b32 s53, s52, s53
label_GG_WaveSearch_Select2:
v_readlane_b32 s24, v36, s53
v_readlane_b32 s25, v37, s53
v_readlane_b32 s26, v38, s53
v_readlane_b32 s27, v39, s53
v_readlane_b32 s52, v50, s53                       // tiles of the gemm
v_readlane_b32 s55, v51, s53                       // inclusive tile prefix
s_add_u32 s14, s14, s53
s_add_u32 s14, s14, 129                            // gemm index + 1
s_nop 4
s_branch label_FOUND
label_GG_WaveSearch_Last3:
s_endpgm                                           // past the last tile of every gemm: no work
label_GG_WaveSearch_Hit3:
s_ff1_i32_b32 s52, s51                             // ff1(cmp_hi)
s_add_u32 s52, s52, 32
s_ff1_i32_b32 s53, s50                             // ff1(cmp_lo)
s_cmp_eq_i32 s53, -1
s_cselect_b32 s53, s52, s53
label_GG_WaveSearch_Select3:
v_readlane_b32 s24, v40, s53
v_readlane_b32 s25, v41, s53
v_readlane_b32 s26, v42, s53
v_readlane_b32 s27, v43, s53
v_readlane_b32 s52, v50, s53                       // tiles of the gemm
v_readlane_b32 s55, v51, s53                       // inclusive tile prefix
s_add_u32 s14, s14, s53
s_add_u32 s14, s14, 193                            // gemm index + 1
s_nop 4
s_branch label_FOUND
label_GG_WaveSearch_Last4:
s_endpgm                                           // past the last tile of every gemm: no work
label_GG_WaveSearch_Hit4:
s_ff1_i32_b32 s52, s51                             // ff1(cmp_hi)
s_add_u32 s52, s52, 32
s_ff1_i32_b32 s53, s50                             // ff1(cmp_lo)
s_cmp_eq_i32 s53, -1
s_cselect_b32 s53, s52, s53
label_GG_WaveSearch_Select4:
v_readlane_b32 s24, v44, s53
v_readlane_b32 s25, v45, s53
v_readlane_b32 s26, v46, s53
v_readlane_b32 s27, v47, s53
v_readlane_b32 s52, v50, s53                       // tiles of the gemm
v_readlane_b32 s55, v51, s53                       // inclusive tile prefix
s_add_u32 s14, s14, s53
s_add_u32 s14, s14, 257                            // gemm index + 1
s_nop 4
s_branch label_FOUND
label_GG_WaveSearch_OneGemm:

/* Grouped Gemm:: prefetch 1 arg load */
s_mov_b32 s14, 1
s_mov_b32 s55, 0
s_load_dwordx4 s[24:27], s[48:49], s54

/* Grouped Gemm:: noLoadLoop */
label_wgTable_noLoadLoop:
s_waitcnt lgkmcnt(0)
s_lshr_b32 s52, s24, 5                             // s52 = s24 / 32
s_and_b32 s50, 31, s24                             // s50 = s24 % 32
s_addc_u32 s52, s52, 0
s_lshr_b32 s53, s25, 5                             // s53 = s25 / 32
s_and_b32 s50, 31, s25                             // s50 = s25 % 32
s_addc_u32 s53, s53, 0
s_mul_i32 s52, s52, s53
s_mul_i32 s52, s52, s26
s_and_b32 s48, s[sgprGSU], 0xfff                   // Restore GSU
s_mul_i32 s52, s52, s48
s_add_u32 s55, s55, s52
s_cmp_lt_u32 s[sgprWorkGroup0], s55                // wg < tiles of every gemm?
s_cbranch_scc1 label_GG_HasTile
s_endpgm                                           // past the last tile of every gemm: no work
label_GG_HasTile:

/* Grouped Gemm:: gemmIndex found */
label_FOUND:
s_sub_u32 s49, s14, 1
s_sub_u32 s48, s55, s52
s_sub_u32 s[sgprWorkGroup0], s[sgprWorkGroup0], s48
/* Check if custom structure pointer is null */
s_and_b32 s16, s[sgprArgType], 0xff                // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s16, 2                                // ArgType == 2 ?
s_cbranch_scc1 label_LoadExternalStruct            // branch if ArgType == 2

/* Grouped Gemm: offset argument address to gemm */
/* Grouped Gemm: offset address from wg_table_start to args_start */
s_lshl2_add_u32 s[sgprKernArgAddress], s20, s[sgprKernArgAddress]
s_addc_u32 s[sgprKernArgAddress+1], s[sgprKernArgAddress+1], 0
/* Grouped Gemm: offset address from args_start to gemm_start */
s_mul_i32 s49, s49, 124                            // KernArgAddressOffset
s_add_u32 s[sgprKernArgAddress], s[sgprKernArgAddress], s49
s_addc_u32 s[sgprKernArgAddress+1], s[sgprKernArgAddress+1], 0

/* Load Kernel Args */
s_load_dwordx16 s[28:43], s[sgprKernArgAddress:sgprKernArgAddress+1], 16 // 16
s_load_dwordx2 s[44:45], s[sgprKernArgAddress:sgprKernArgAddress+1], 80 // 80
s_branch label_LoadExternalStructEnd
label_LoadExternalStruct:
/* Grouped Gemm: offset address from args_start to gemm_start */
s_mul_i32 s49, s49, 228
s_add_u32 s[sgprKernArgAddress], s[sgprKernArgAddress], s49
s_addc_u32 s[sgprKernArgAddress+1], s[sgprKernArgAddress+1], 0
s_load_dwordx2 s[sgprAddressD:sgprAddressD+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x10
s_load_dwordx2 s[sgprAddressC:sgprAddressC+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x18
s_load_dwordx2 s[sgprAddressA:sgprAddressA+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x20
s_load_dwordx2 s[sgprAddressB:sgprAddressB+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x28
s_load_dwordx2 s[sgprStridesD:sgprStridesD+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x30
s_load_dwordx2 s[sgprStridesC:sgprStridesC+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x38
s_load_dwordx2 s[sgprStridesA:sgprStridesA+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x40
s_load_dwordx2 s[sgprStridesB:sgprStridesB+1], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x48
s_load_dword s[sgprAlpha], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x50
// Read Beta
s_load_dword s37, s[sgprKernArgAddress:sgprKernArgAddress+1], 96 // 96
label_LoadExternalStructEnd:
/* init: add vgpr [6...24) to pool */
/* init: add vgpr [0...0) to pool */
/* init: add agpr [0...4) to pool */

/******************************************/
/* Local Read Addresses                   */
/******************************************/

/* local read addresses: tile assignments a/b */
/* lr0I */
v_and_b32 v7, 63, v[vgprSerial]                    // 0. thread id in wave: wtid = tid % wavelength(64)
v_and_b32 v6, 15, v7                               // 1. N offset: nIdx = wtid % MI_N(16)
v_lshlrev_b32 v6, 5, v6                            // 1. N offset: nOffset = nIdx * nStride(32)
/* Skip. 2. block offset: bnOffset = 0 when num1DBlocks = 1 */
                                                   // 4. apply VectorWidth: bnOffset = bnOffset * vw(1) (multiplier is 1, do nothing)
v_lshrrev_b32 v7, 4, v7                            // 5. K offset: kIdx = wtid / (MIN(16) * MIBB(1))
v_lshl_add_u32 v6, v7, 2, v6                       // 5. K offset: lrKOffset = kIdx * mStride(4); 6. offset in wave: lrOffset = bnOffset + lrKOffset
v_lshrrev_b32 v10, 6, v[vgprSerial]                // 7. wave offset in N dimen: wtid = tid / dividedForWaveId(64)
v_and_b32 v10, 1, v10                              // 7. wave offset in M dimen: wtid0 = wtid / num1DWaves(2)
v_lshl_add_u32 v6, v10, 9, v6                      // 7. wave offset in M dimen: wOffset = wtid0 * W0Stride(512); 7. final local read offset: flrOffset = lrOffset + WOffset
/* lr1J */
v_and_b32 v8, 63, v[vgprSerial]                    // 0. thread id in wave: wtid = tid % wavelength(64)
v_and_b32 v7, 15, v8                               // 1. N offset: nIdx = wtid % MI_N(16)
                                                   // 1. N offset: nOffset = nIdx * nStride(1) (multiplier is 1, do nothing)
/* Skip. 2. block offset: bnOffset = 0 when num1DBlocks = 1 */
                                                   // 4. apply VectorWidth: bnOffset = bnOffset * vw(1) (multiplier is 1, do nothing)
v_lshrrev_b32 v8, 4, v8                            // 5. K offset: kIdx = wtid / (MIN(16) * MIBB(1))
v_lshl_add_u32 v7, v8, 7, v7                       // 5. K offset: lrKOffset = kIdx * mStride(128); 6. offset in wave: lrOffset = bnOffset + lrKOffset
v_lshrrev_b32 v9, 7, v[vgprSerial]                 // 7. wave offset in N dimen: wtid = tid / dividedForWaveId(128)
v_and_b32 v9, 1, v9                                // 7. wave offset in M dimen: wtid0 = wtid / num1DWaves(2)
v_lshl_add_u32 v7, v9, 4, v7                       // 7. wave offset in M dimen: wOffset = wtid0 * W0Stride(16); 7. final local read offset: flrOffset = lrOffset + WOffset

/* local read addresses: final offsets a */
v_lshrrev_b32 v8, 6, v[vgprSerial]                 // 8 = Serial / 64
v_lshrrev_b32 v8, 2, v8                            // LSU offset: Get LSU wave_id
s_mov_b32 s16, 32                                  // LSU offset: stride = lsuStride(32) when umlds==True
v_mul_lo_u32 v8, s16, v8                           // LSU offset: lsuoffset = wave_id*lsuStride*(MT0+PAD)
v_add_u32 v[vgprLocalReadAddrA], v8, v6            // Final Offset: offset = (lro0+lsuoffset)*bpeDS
v_lshlrev_b32 v[vgprLocalReadAddrA], 1, v[vgprLocalReadAddrA] //  (multiple bpe)
v_lshrrev_b32 v9, 7, v[vgprLocalReadAddrA]         // Final Offset: padding 8 per block 128
v_lshl_add_u32 v[vgprLocalReadAddrA], v9, 3, v[vgprLocalReadAddrA] // Final Offset: padding 8 per block 128

/* local read addresses: final offsets b */
v_lshrrev_b32 v6, 6, v[vgprSerial]                 // 6 = Serial / 64
v_lshrrev_b32 v6, 2, v6                            // LSU offset: Get LSU wave_id
s_mov_b32 s16, 1024                                // LSU offset: stride = lsuStride(32)*(MT1(32) + PAD1(0))
v_mul_lo_u32 v6, s16, v6                           // LSU offset: lsuoffset = wave_id*lsuStride*(MT1+PAD)
v_add_u32 v[vgprLocalReadAddrB], v6, v7            // Final Offset: offset = (lro1+lsuoffset)*bpeDS
v_lshlrev_b32 v[vgprLocalReadAddrB], 1, v[vgprLocalReadAddrB] //  (multiple bpe)
v_lshrrev_b32 v8, 8, v[vgprLocalReadAddrB]         // Final Offset: padding 32 per block 256
v_lshl_add_u32 v[vgprLocalReadAddrB], v8, 5, v[vgprLocalReadAddrB] // Final Offset: padding 32 per block 256

/* local read addresses: declare addresses a */

/* local read addresses: declare addresses b */
v_add_co_u32 v[vgprLocalReadAddrB+0], vcc, 0x880, v[vgprLocalReadAddrB+0] //  += LdsOffsetB (lower)

/******************************************/
/* Local Write Addresses                  */
/******************************************/
/* LVCA = 32 */
/* v7 = A-unroll = serial%LVCA */
v_lshrrev_b32 v6, 5, v[vgprSerial]                 // 6 = Serial / 32
v_and_b32 v7, 31, v[vgprSerial]                    // 7 = Serial % 32
v_mov_b32 v10, v7                                  // copy for GlobalSplitU
/* LVCB = 32 */
/* v9 = B-unroll = serial/LVCB */
v_lshrrev_b32 v9, 5, v[vgprSerial]                 // 9 = Serial / 32
v_and_b32 v8, 31, v[vgprSerial]                    // 8 = Serial % 32
v_mov_b32 v11, v9                                  // copy for GlobalSplitU
/* lwaUnrollAssignmentA = v10 */
/* lwaUnrollAssignmentB = v11 */

/* local write addresses: first offset a */
v_mul_u32_u24 v[vgprLocalWriteAddrA], 0x20, v6     // lwAL**(DepthU_Compute + PAD)
v_add_u32 v[vgprLocalWriteAddrA], v10, v[vgprLocalWriteAddrA] // lwFOA = (lwAA + lwAL*(DepthU+PAD))
v_lshlrev_b32 v[vgprLocalWriteAddrA], 1, v[vgprLocalWriteAddrA] //  (multiple bpe)
v_lshrrev_b32 v12, 7, v[vgprLocalWriteAddrA]       // padding 8 per block 128
v_lshl_add_u32 v[vgprLocalWriteAddrA], v12, 3, v[vgprLocalWriteAddrA] // padding 8 per block 128

/* local write addresses: first offset b */
v_mul_u32_u24 v[vgprLocalWriteAddrB], 0x20, v11    // lwBL**(MTB + PAD)
v_add_u32 v[vgprLocalWriteAddrB], v8, v[vgprLocalWriteAddrB] // lwFOB = (lwBB + lwBL*(MT1J+PAD))
v_lshlrev_b32 v[vgprLocalWriteAddrB], 1, v[vgprLocalWriteAddrB] //  (multiple bpe)
v_lshrrev_b32 v12, 8, v[vgprLocalWriteAddrB]       // padding 32 per block 256
v_lshl_add_u32 v[vgprLocalWriteAddrB], v12, 5, v[vgprLocalWriteAddrB] // padding 32 per block 256
v_add_co_u32 v[vgprLocalWriteAddrB], vcc, 0x880, v[vgprLocalWriteAddrB] // lwFOB = lw1J + lwL*MT1J + LDS_OFFSET_B=2176
s_lshr_b32 s[sgprNumWorkGroups0], s[sgprSizesFree+0], 5 // s[sgprNumWorkGroups0] = s[sgprSizesFree+0] / 32
s_and_b32 s16, 31, s[sgprSizesFree+0]              // s16 = s[sgprSizesFree+0] % 32
s_cmp_gt_u32 s16, 0                                // Check if remainder > 0
s_addc_u32 s[sgprNumWorkGroups0], s[sgprNumWorkGroups0], 0 // Increment if remainder > 0
s_lshr_b32 s[sgprNumWorkGroups1], s[sgprSizesFree+1], 5 // s[sgprNumWorkGroups1] = s[sgprSizesFree+1] / 32
s_and_b32 s16, 31, s[sgprSizesFree+1]              // s16 = s[sgprSizesFree+1] % 32
s_cmp_gt_u32 s16, 0                                // Check if remainder > 0
s_addc_u32 s[sgprNumWorkGroups1], s[sgprNumWorkGroups1], 0 // Increment if remainder > 0
s_waitcnt lgkmcnt(0)                               // wait for 60/0 bytes of kern args over preload

/* Early stop if N(SizeFreeJ) == 0 */
s_cmp_eq_u32 s[sgprSizeJ], 0
s_cbranch_scc0 label_NoEarlyStop_N0
label_EarlyStop_if_N_is_0:
s_endpgm
label_NoEarlyStop_N0:

/* remap wg from 1D(idxWG012) to 3D(wg2,wg1,wg0) */
/* wg2 = idxWG012 * smallMagicNumber(1/(numWG0*numWG1)) */
s_mul_i32 s16, s[sgprNumWorkGroups0], s[sgprNumWorkGroups1]
s_and_b32 s17, s[sgprGSU], 0xfff                   // Restore GSU
s_mul_i32 s16, s16, s17
v_cvt_f32_u32 v12, s16                             // s16 = s[sgprWorkGroup0] / s16
v_rcp_iflag_f32 v12, v12                           // s16 = s[sgprWorkGroup0] / s16
v_mov_b32 v13, 0x4f7ffffe                          // 2^32 - 512
v_mul_f32 v12, v13, v12                            // 2^32 / divisor
v_cvt_u32_f32 v12, v12                             // s16 = s[sgprWorkGroup0] / s16
v_mul_lo_u32 v13, v12, s16                         // refine 2^32 / divisor
v_sub_u32 v13, 0, v13                              // refine 2^32 / divisor
v_mul_hi_u32 v13, v12, v13                         // refine 2^32 / divisor
v_add_u32 v12, v12, v13                            // refine 2^32 / divisor
v_mul_hi_u32 v12, s[sgprWorkGroup0], v12           // s16 = s[sgprWorkGroup0] / s16
v_mul_lo_u32 v13, v12, s16                         // s16 = s[sgprWorkGroup0] / s16
v_sub_u32 v13, s[sgprWorkGroup0], v13              // s16 = s[sgprWorkGroup0] / s16
v_cmpx_ge_u32 exec, v13, s16                       // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s16                            // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v13, s16                       // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s16                            // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s16, v12                       // quotient
s_mov_b32 s[sgprWorkGroup2], s16
/* idxWG01 = idxWG012 - wg2 * numWG0 * numWG1 */
s_mul_i32 s16, s[sgprNumWorkGroups1], s[sgprNumWorkGroups0]
s_mul_i32 s16, s16, s[sgprWorkGroup2]
s_mul_i32 s16, s16, s17
s_sub_u32 s[sgprWorkGroup0], s[sgprWorkGroup0], s16
/* wg1 = idxWG01 * smallMagicNumber(1/numWG0) */
v_cvt_f32_u32 v12, s[sgprNumWorkGroups0]           // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_rcp_iflag_f32 v12, v12                           // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_mov_b32 v13, 0x4f7ffffe                          // 2^32 - 512
v_mul_f32 v12, v13, v12                            // 2^32 / divisor
v_cvt_u32_f32 v12, v12                             // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_mul_lo_u32 v13, v12, s[sgprNumWorkGroups0]       // refine 2^32 / divisor
v_sub_u32 v13, 0, v13                              // refine 2^32 / divisor
v_mul_hi_u32 v13, v12, v13                         // refine 2^32 / divisor
v_add_u32 v12, v12, v13                            // refine 2^32 / divisor
v_mul_hi_u32 v12, s[sgprWorkGroup0], v12           // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_mul_lo_u32 v13, v12, s[sgprNumWorkGroups0]       // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_sub_u32 v13, s[sgprWorkGroup0], v13              // s16 = s[sgprWorkGroup0] / s[sgprNumWorkGroups0]
v_cmpx_ge_u32 exec, v13, s[sgprNumWorkGroups0]     // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprNumWorkGroups0]          // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v13, s[sgprNumWorkGroups0]     // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprNumWorkGroups0]          // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s16, v12                       // quotient
s_mov_b32 s[sgprWorkGroup1], s16
/* wg0 = idxWG01 - wg1 * numWG0 */
s_mul_i32 s16, s[sgprWorkGroup1], s[sgprNumWorkGroups0]
s_sub_u32 s[sgprWorkGroup0], s[sgprWorkGroup0], s16

/* Early stop if wg exceed */
s_cmp_ge_u32 s[sgprWorkGroup2], s[sgprSizesFree+2]
s_cbranch_scc0 label_NoEarlyStop_wgExceed
label_EarlyStop_if_wg_exceed:
s_endpgm
label_NoEarlyStop_wgExceed:

label_MultiGemmEnd:
.set sgprSrdA, 48
.set sgprSrdB, 52
.set sgprShadowLimitA, 56
.set sgprShadowLimitB, 58
.set sgprStaggerUIter, 47
.set sgprWrapUA, 60
.set sgprWrapUB, 62
.set sgprGlobalReadIncsA, 64
.set sgprGlobalReadIncsB, 65
.set sgprScalarGlobalReadOffsetA, 66
.set sgprScalarGlobalReadOffsetB, 69
s_and_b32 s16, s[sgprArgType], 0xff                // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s16, 3                                // ArgType == 3 for General Batched GEMM
s_cbranch_scc1 label_Skip_Address_Prepad_For_Pointer_Array
s_sub_u32 s[sgprAddressA+0], s[sgprAddressA+0], 2  // pre-pad to make room for possible pointer shift
s_subb_u32 s[sgprAddressA+1], s[sgprAddressA+1], 0 // pre-pad to make room for possible pointer shift
s_sub_u32 s[sgprAddressB+0], s[sgprAddressB+0], 2  // pre-pad to make room for possible pointer shift
s_subb_u32 s[sgprAddressB+1], s[sgprAddressB+1], 0 // pre-pad to make room for possible pointer shift
label_Skip_Address_Prepad_For_Pointer_Array:  /// Skip pre-padding of address for pointer array case

/* Short circuit condition if Alpha == 0, then sumDims=0 */
v_cmp_eq_f32 vcc, s[sgprAlpha], 0.0                // s[Alpha] == 0.0f ?
s_cbranch_vccz label_AlphaNonZero                  // branch if s[Alpha] != 0
s_mov_b32 s[sgprSizesSum+0], 0                     // Set summation dim=0 if Alpha == 0
label_AlphaNonZero:

/******************************************/
/* Begin setupNewTile                     */
/******************************************/

/* global read addresses: work-group */
/* graWorkGroup mapping */
s_and_b32 s16, s[sgprGSU], 0xfff                   // Restore GSU
s_cmp_eq_u32 s16, 1                                // GSU == 1 ?
s_cbranch_scc1 label_GSU                           // branch if GSU == 1
// GSU-not-WGMapRR :nwg1 = (size1J + MT1J - 1) / MT1J;
s_and_b32 s16, s[sgprGSU], 0x4000                  // SCC = (GSUWGMRR == 1) ?
s_cbranch_scc1 label_GSUWGMRR                      // branch if GSUWGMRR == 1
s_and_b32 s16, s[sgprGSU], 0xfff                   // Restore GSU
v_cvt_f32_u32 v12, s16                             // s[sgprWorkGroup1] = s[sgprWorkGroup1] / s16
v_rcp_iflag_f32 v12, v12                           // s[sgprWorkGroup1] = s[sgprWorkGroup1] / s16
v_mov_b32 v13, 0x4f7ffffe                          // 2^32 - 512
v_mul_f32 v12, v13, v12                            // 2^32 / divisor
v_cvt_u32_f32 v12, v12                             // s[sgprWorkGroup1] = s[sgprWorkGroup1] / s16
v_mul_lo_u32 v13, v12, s16                         // refine 2^32 / divisor
v_sub_u32 v13, 0, v13                              // refine 2^32 / divisor
v_mul_hi_u32 v13, v12, v13                         // refine 2^32 / divisor
v_add_u32 v12, v12, v13                            // refine 2^32 / divisor
v_mul_hi_u32 v12, s[sgprWorkGroup1], v12           // s[sgprWorkGroup1] = s[sgprWorkGroup1] / s16
v_mul_lo_u32 v13, v12, s16                         // s[sgprWorkGroup1] = s[sgprWorkGroup1] / s16
v_sub_u32 v13, s[sgprWorkGroup1], v13              // s[sgprGSUSumIdx] = s[sgprWorkGroup1] % s16
v_cmpx_ge_u32 exec, v13, s16                       // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s16                            // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v13, s16                       // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s16                            // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s[sgprWorkGroup1], v12         // quotient
v_readfirstlane_b32 s[sgprGSUSumIdx], v13          // remainder
s_branch label_GSUWGMRR_End
label_GSUWGMRR:
v_cvt_f32_u32 v12, s[sgprNumWorkGroups1]           // s[sgprGSUSumIdx] = s[sgprWorkGroup1] / s[sgprNumWorkGroups1]
v_rcp_iflag_f32 v12, v12                           // s[sgprGSUSumIdx] = s[sgprWorkGroup1] / s[sgprNumWorkGroups1]
v_mov_b32 v13, 0x4f7ffffe                          // 2^32 - 512
v_mul_f32 v12, v13, v12                            // 2^32 / divisor
v_cvt_u32_f32 v12, v12                             // s[sgprGSUSumIdx] = s[sgprWorkGroup1] / s[sgprNumWorkGroups1]
v_mul_lo_u32 v13, v12, s[sgprNumWorkGroups1]       // refine 2^32 / divisor
v_sub_u32 v13, 0, v13                              // refine 2^32 / divisor
v_mul_hi_u32 v13, v12, v13                         // refine 2^32 / divisor
v_add_u32 v12, v12, v13                            // refine 2^32 / divisor
v_mul_hi_u32 v12, s[sgprWorkGroup1], v12           // s[sgprGSUSumIdx] = s[sgprWorkGroup1] / s[sgprNumWorkGroups1]
v_mul_lo_u32 v13, v12, s[sgprNumWorkGroups1]       // s[sgprGSUSumIdx] = s[sgprWorkGroup1] / s[sgprNumWorkGroups1]
v_sub_u32 v13, s[sgprWorkGroup1], v13              // s[sgprWorkGroup1] = s[sgprWorkGroup1] % s[sgprNumWorkGroups1]
v_cmpx_ge_u32 exec, v13, s[sgprNumWorkGroups1]     // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprNumWorkGroups1]          // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v13, s[sgprNumWorkGroups1]     // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprNumWorkGroups1]          // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s[sgprGSUSumIdx], v12          // quotient
v_readfirstlane_b32 s[sgprWorkGroup1], v13         // remainder
label_GSUWGMRR_End:
s_mov_b32 s[sgprGSULog2BpeC], 2
s_mov_b32 s[sgprGSULog2BpeD], 2
s_branch label_GSU_End
label_GSU:
s_mov_b64 s[sgprGSUSumIdx:sgprGSUSumIdx+1], 0      // Set GSUSumIdx to 0
s_mov_b32 s[sgprGSULog2BpeC], 2
s_mov_b32 s[sgprGSULog2BpeD], 2
label_GSU_End:
/* WGM Calculation */
s_mov_b32 s16, s[sgprWGM]                          // Restore WGM
s_sext_i32_i16 s16, s16                            // Restore WGM
s_cmp_gt_i32 s16, 1                                // WGM > 1 ?
s_cbranch_scc1 label_WGMPositive                   // branch if WGM > 1
s_cmp_ge_i32 s16, 0                                // WGM >= 0 ?
s_cbranch_scc1 label_WGM                           // branch if WGM >= 0
s_abs_i32 s16, s16                                 // abs(WGM)
v_cvt_f64_u32 v[12:13], s16                        // s17 = s[sgprWorkGroup0] / s16
v_rcp_f64 v[12:13], v[12:13]                       // s17 = s[sgprWorkGroup0] / s16
v_cvt_f64_u32 v[14:15], s[sgprWorkGroup0]          // s17 = s[sgprWorkGroup0] / s16
v_mul_f64 v[12:13], v[12:13], v[14:15]             // s17 = s[sgprWorkGroup0] / s16
v_cvt_u32_f64 v12, v[12:13]                        // s17 = s[sgprWorkGroup0] / s16
v_mul_lo_u32 v13, v12, s16                         // s17 = s[sgprWorkGroup0] / s16
v_sub_u32 v14, s[sgprWorkGroup0], v13              // s17 = s[sgprWorkGroup0] / s16
v_cmpx_ge_u32 exec, v14, s16                       // s17 = s[sgprWorkGroup0] / s16
v_add_u32 v12, v12, 1                              // s17 = s[sgprWorkGroup0] / s16
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s17, v12                       // quotient
s_mul_i32 s20, s17, s16                            // quotient * non-magic divisor
s_sub_u32 s20, s[sgprWorkGroup0], s20              // WorkGroup0=remainder
s_mul_i32 s20, s20, s[sgprNumWorkGroups1]          // (wg1 % WGM)*NumWorkGroups1
s_add_u32 s20, s20, s[sgprWorkGroup1]              // wgSerial = wg0 + (wg1 % WGM)*NumWorkGroups1
v_cvt_f64_u32 v[12:13], s16                        // s18 = s[sgprNumWorkGroups0] / s16
v_rcp_f64 v[12:13], v[12:13]                       // s18 = s[sgprNumWorkGroups0] / s16
v_cvt_f64_u32 v[14:15], s[sgprNumWorkGroups0]      // s18 = s[sgprNumWorkGroups0] / s16
v_mul_f64 v[12:13], v[12:13], v[14:15]             // s18 = s[sgprNumWorkGroups0] / s16
v_cvt_u32_f64 v12, v[12:13]                        // s18 = s[sgprNumWorkGroups0] / s16
v_mul_lo_u32 v13, v12, s16                         // s18 = s[sgprNumWorkGroups0] / s16
v_sub_u32 v14, s[sgprNumWorkGroups0], v13          // s18 = s[sgprNumWorkGroups0] / s16
v_cmpx_ge_u32 exec, v14, s16                       // s18 = s[sgprNumWorkGroups0] / s16
v_add_u32 v12, v12, 1                              // s18 = s[sgprNumWorkGroups0] / s16
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s18, v12                       // quotient
s_mul_i32 s19, s16, s18                            // quotient * non-magic divisor
s_sub_u32 s19, s[sgprNumWorkGroups0], s19          // NumWorkGroups0=remainder
s_cmp_eq_u32 s19, 0                                // remainder == 0 ?
s_cmov_b32 s19, s16                                // remainder = WGM if remainder == 0
s_cmp_ge_u32 s17, s18                              // blockId >= numFullBlocks ?
s_cselect_b32 s18, s19, s16
v_cvt_f64_u32 v[12:13], s18                        // s[sgprWorkGroup1] = s20 / s18
v_rcp_f64 v[12:13], v[12:13]                       // s[sgprWorkGroup1] = s20 / s18
v_cvt_f64_u32 v[14:15], s20                        // s[sgprWorkGroup1] = s20 / s18
v_mul_f64 v[12:13], v[12:13], v[14:15]             // s[sgprWorkGroup1] = s20 / s18
v_cvt_u32_f64 v12, v[12:13]                        // s[sgprWorkGroup1] = s20 / s18
v_mul_lo_u32 v13, v12, s18                         // s[sgprWorkGroup1] = s20 / s18
v_sub_u32 v14, s20, v13                            // s[sgprWorkGroup1] = s20 / s18
v_cmpx_ge_u32 exec, v14, s18                       // s[sgprWorkGroup1] = s20 / s18
v_add_u32 v12, v12, 1                              // s[sgprWorkGroup1] = s20 / s18
s_mov_b64 exec, -1                                 // Reset exec
v_mul_lo_u32 v13, v12, s18                         // s[sgprWorkGroup1] = s20 / s18
v_sub_u32 v14, s20, v13                            // s[sgprWorkGroup1] = s20 / s18
v_readfirstlane_b32 s[sgprWorkGroup1], v12         // quotient
v_readfirstlane_b32 s[sgprWorkGroup0], v14         // remainder
s_mul_i32 s[sgprWorkGroup0], s[sgprWorkGroup1], s18 // quotient * non-magic divisor
s_sub_u32 s[sgprWorkGroup0], s20, s[sgprWorkGroup0] // WorkGroup0=remainder
s_mul_i32 s17, s17, s16                            // blockId * WGM
s_add_u32 s[sgprWorkGroup0], s[sgprWorkGroup0], s17 // wg1 += blockId * WGM
s_branch label_WGM
label_WGMPositive:
s_mov_b32 s16, s16                                 // WGM
v_cvt_f64_u32 v[12:13], s16                        // s17 = s[sgprWorkGroup1] / s16
v_rcp_f64 v[12:13], v[12:13]                       // s17 = s[sgprWorkGroup1] / s16
v_cvt_f64_u32 v[14:15], s[sgprWorkGroup1]          // s17 = s[sgprWorkGroup1] / s16
v_mul_f64 v[12:13], v[12:13], v[14:15]             // s17 = s[sgprWorkGroup1] / s16
v_cvt_u32_f64 v12, v[12:13]                        // s17 = s[sgprWorkGroup1] / s16
v_mul_lo_u32 v13, v12, s16                         // s17 = s[sgprWorkGroup1] / s16
v_sub_u32 v14, s[sgprWorkGroup1], v13              // s17 = s[sgprWorkGroup1] / s16
v_cmpx_ge_u32 exec, v14, s16                       // s17 = s[sgprWorkGroup1] / s16
v_add_u32 v12, v12, 1                              // s17 = s[sgprWorkGroup1] / s16
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s17, v12                       // quotient
s_mul_i32 s20, s17, s16                            // quotient * non-magic divisor
s_sub_u32 s20, s[sgprWorkGroup1], s20              // WorkGroup1=remainder
s_mul_i32 s20, s20, s[sgprNumWorkGroups0]          // (wg1 % WGM)*NumWorkGroups0
s_add_u32 s20, s20, s[sgprWorkGroup0]              // wgSerial = wg0 + (wg1 % WGM)*NumWorkGroups0
v_cvt_f64_u32 v[12:13], s16                        // s18 = s[sgprNumWorkGroups1] / s16
v_rcp_f64 v[12:13], v[12:13]                       // s18 = s[sgprNumWorkGroups1] / s16
v_cvt_f64_u32 v[14:15], s[sgprNumWorkGroups1]      // s18 = s[sgprNumWorkGroups1] / s16
v_mul_f64 v[12:13], v[12:13], v[14:15]             // s18 = s[sgprNumWorkGroups1] / s16
v_cvt_u32_f64 v12, v[12:13]                        // s18 = s[sgprNumWorkGroups1] / s16
v_mul_lo_u32 v13, v12, s16                         // s18 = s[sgprNumWorkGroups1] / s16
v_sub_u32 v14, s[sgprNumWorkGroups1], v13          // s18 = s[sgprNumWorkGroups1] / s16
v_cmpx_ge_u32 exec, v14, s16                       // s18 = s[sgprNumWorkGroups1] / s16
v_add_u32 v12, v12, 1                              // s18 = s[sgprNumWorkGroups1] / s16
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s18, v12                       // quotient
s_mul_i32 s19, s16, s18                            // quotient * non-magic divisor
s_sub_u32 s19, s[sgprNumWorkGroups1], s19          // NumWorkGroups1=remainder
s_cmp_eq_u32 s19, 0                                // remainder == 0 ?
s_cmov_b32 s19, s16                                // remainder = WGM if remainder == 0
s_cmp_ge_u32 s17, s18                              // blockId >= numFullBlocks ?
s_cselect_b32 s18, s19, s16
v_cvt_f64_u32 v[12:13], s18                        // s[sgprWorkGroup0] = s20 / s18
v_rcp_f64 v[12:13], v[12:13]                       // s[sgprWorkGroup0] = s20 / s18
v_cvt_f64_u32 v[14:15], s20                        // s[sgprWorkGroup0] = s20 / s18
v_mul_f64 v[12:13], v[12:13], v[14:15]             // s[sgprWorkGroup0] = s20 / s18
v_cvt_u32_f64 v12, v[12:13]                        // s[sgprWorkGroup0] = s20 / s18
v_mul_lo_u32 v13, v12, s18                         // s[sgprWorkGroup0] = s20 / s18
v_sub_u32 v14, s20, v13                            // s[sgprWorkGroup0] = s20 / s18
v_cmpx_ge_u32 exec, v14, s18                       // s[sgprWorkGroup0] = s20 / s18
v_add_u32 v12, v12, 1                              // s[sgprWorkGroup0] = s20 / s18
s_mov_b64 exec, -1                                 // Reset exec
v_mul_lo_u32 v13, v12, s18                         // s[sgprWorkGroup0] = s20 / s18
v_sub_u32 v14, s20, v13                            // s[sgprWorkGroup0] = s20 / s18
v_readfirstlane_b32 s[sgprWorkGroup0], v12         // quotient
v_readfirstlane_b32 s[sgprWorkGroup1], v14         // remainder
s_mul_i32 s[sgprWorkGroup1], s[sgprWorkGroup0], s18 // quotient * non-magic divisor
s_sub_u32 s[sgprWorkGroup1], s20, s[sgprWorkGroup1] // WorkGroup1=remainder
s_mul_i32 s17, s17, s16                            // blockId * WGM
s_add_u32 s[sgprWorkGroup1], s[sgprWorkGroup1], s17 // wg1 += blockId * WGM
label_WGM:

/* global read addresses: tile offset assignment a */
/* graTileAssignmentA = v6 */

/* global read addresses: tile offset assignment b */
/* graTileAssignmentB = v8 */

/* global read addresses: unroll assignment a */
/* v7 */

/* global read addresses: unroll assignment b */
/* v9 */

/* global read addresses: other free assignments */
/* s[sgprWorkGroup2] */

/* global read addresses: tile offsets a */

/* global read addresses: tile offsets b */

/* global read addresses: unroll offsets a */

/* global read addresses: unroll offsets b */

/* global read addresses: addresses a */
/* max read offset = size[n] * stride[n-1] */
s_mul_hi_u32 s19, s[sgprWorkGroup0], 32            // WorkGroup[01] * MT
s_mul_i32 s18, s[sgprWorkGroup0], 32               // WorkGroup[01] * MT
s_mul_hi_u32 s19, s18, s[sgprStrideA0I]            // tlu=0, scaled tile-offset by stride
s_mul_i32 s18, s18, s[sgprStrideA0I]               // tlu=0, scaled tile-offset by stride
s_and_b32 s16, s[sgprGSU], 0x8000                  // SCC = (GSUC == 1) ?
s_cbranch_scc1 label_GSUC_A                        // branch if GSUC == 1
s_mul_hi_u32 s17, 32, s[sgprGSUSumIdx]             // gsuOffset = DepthU*GSUSumIdx
s_mul_i32 s16, 32, s[sgprGSUSumIdx]                // gsuOffset = DepthU*GSUSumIdx
s_branch label_GSUC_A_End
label_GSUC_A:
s_lshr_b32 s[sgprLoopCounterL], s[sgprSizesSum], 5 // s[LoopCounterL] = s[sgprSizesSum] / 32
s_and_b32 s[sgprGSUSumIdx+1], s[sgprGSU], 0xfff    // Restore GSU
v_cvt_f32_u32 v12, s[sgprGSUSumIdx+1]              // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_rcp_iflag_f32 v12, v12                           // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_mov_b32 v13, 0x4f7ffffe                          // 2^32 - 512
v_mul_f32 v12, v13, v12                            // 2^32 / divisor
v_cvt_u32_f32 v12, v12                             // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_mul_lo_u32 v13, v12, s[sgprGSUSumIdx+1]          // refine 2^32 / divisor
v_sub_u32 v13, 0, v13                              // refine 2^32 / divisor
v_mul_hi_u32 v13, v12, v13                         // refine 2^32 / divisor
v_add_u32 v12, v12, v13                            // refine 2^32 / divisor
v_mul_hi_u32 v12, s[sgprLoopCounterL], v12         // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_mul_lo_u32 v13, v12, s[sgprGSUSumIdx+1]          // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_sub_u32 v13, s[sgprLoopCounterL], v13            // s[sgprGSUSumIdx+1] = s[sgprLoopCounterL] % s[sgprGSUSumIdx+1]
v_cmpx_ge_u32 exec, v13, s[sgprGSUSumIdx+1]        // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprGSUSumIdx+1]             // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v13, s[sgprGSUSumIdx+1]        // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprGSUSumIdx+1]             // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s[sgprLoopCounterL], v12       // quotient
v_readfirstlane_b32 s[sgprGSUSumIdx+1], v13        // remainder
s_mul_i32 s17, s[sgprLoopCounterL], s[sgprGSUSumIdx] // quotient*GSUSumIdx
s_add_u32 s16, 1, s[sgprLoopCounterL]              // quotient+1
s_add_u32 s17, s17, s[sgprGSUSumIdx+1]             // quotient*GSUSumIdx+remainder
s_mul_i32 s16, s16, s[sgprGSUSumIdx]               // (quotient+1)*GSUSumIdx
s_cmp_lt_u32 s[sgprGSUSumIdx], s[sgprGSUSumIdx+1]  // gsuSumIdx < numIterPerWgRemainder
s_cselect_b32 s16, s16, s17                        // (quotient+1)*GSUSumIdx if needed
s_mul_hi_u32 s17, s16, 32                          // gsuOffset = DepthU*accumulatedNumOfLoopCounterL
s_mul_i32 s16, s16, 32                             // gsuOffset = DepthU*accumulatedNumOfLoopCounterL
label_GSUC_A_End:
s_add_u32 s18, s18, s16                            // accum GsuOffset term to tilestart
s_addc_u32 s19, s19, s17                           // accum GsuOffset term to tilestart
s_mov_b64 s[sgprShadowLimitA+0:sgprShadowLimitA+0+1], 1 // Init tensor size
s_sub_u32 s16, s[sgprSizeL], 1                     // (size-1)
s_mul_hi_u32 s17, constStrideAL, s16               // stride x (size-1)
s_mul_i32 s16, constStrideAL, s16                  // stride x (size-1)
s_add_u32 s[sgprShadowLimitA+0], s[sgprShadowLimitA+0], s16 // sum tensor size
s_addc_u32 s[sgprShadowLimitA+1], s[sgprShadowLimitA+1], s17 // sum tensor size
s_sub_u32 s16, s[sgprSizeI], 1                     // (size-1)
s_mul_hi_u32 s17, s[sgprStrideA0I], s16            // stride x (size-1)
s_mul_i32 s16, s[sgprStrideA0I], s16               // stride x (size-1)
s_add_u32 s[sgprShadowLimitA+0], s[sgprShadowLimitA+0], s16 // sum tensor size
s_addc_u32 s[sgprShadowLimitA+1], s[sgprShadowLimitA+1], s17 // sum tensor size
s_sub_u32 s[sgprShadowLimitA+0], s[sgprShadowLimitA+0], s18 // sub tileStart
s_subb_u32 s[sgprShadowLimitA+1], s[sgprShadowLimitA+1], s19 // sub tileStart
s_lshl_b64 s[sgprShadowLimitA:sgprShadowLimitA+1], s[sgprShadowLimitA:sgprShadowLimitA+1], 1 // Set limit to use bytes (multiple bpe)
s_add_u32 s[sgprShadowLimitA+0], s[sgprShadowLimitA+0], 2 // extend limit for pre-pad
s_addc_u32 s[sgprShadowLimitA+1], s[sgprShadowLimitA+1], 0 // extend limit for pre-pad
s_cmp_eq_u32 s[sgprShadowLimitA+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdA+2], s[sgprShadowLimitA+0], BufferLimit // Move shadow to real if we are within 2^32
s_and_b32 s20, s[sgprArgType], 0xff                // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s20, 3                                // ArgType == 3 for General Batched GEMM
s_cbranch_scc0 label_StridedBatchedGemmLoadA
s_mul_i32 s16, 8, s[sgprWorkGroup2]                // Compute Offset into Pointer Array
s_cmp_eq_u32 s[sgprSizesSum], 0x0                  // Don't dereference Pointer array if SizesSum == 0
s_cbranch_scc1 label_StridedBatchedGemmLoadA_End
s_add_u32 s16, s16, s[sgprAddressA+0]              // Offsetting to the location [Lower half of address]
s_addc_u32 s17, s[sgprAddressA+1], 0               // Offsetting to the location [Higher half of address]
s_load_dwordx2 s[sgprSrdA:sgprSrdA+1], s[16:17], 0 // Load the Matrix Address in the Pointer Array
s_waitcnt lgkmcnt(0)                               // Wait for pointer-array SRD load before reusing base SGPR
s_load_dwordx2 s[16:17], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x8c // Load batchOffsetA from kernel args
s_waitcnt lgkmcnt(0)                               // Wait for Matrix Address and Batch Offset Loads
s_add_u32 s[sgprSrdA+0], s[sgprSrdA+0], s16        // Add batch offset to A address (low)
s_addc_u32 s[sgprSrdA+1], s[sgprSrdA+1], s17       // Add batch offset to A address (high)
s_sub_u32 s[sgprSrdA+0], s[sgprSrdA+0], 2          // pre-pad to make room for possible pointer shift
s_subb_u32 s[sgprSrdA+1], s[sgprSrdA+1], 0         // pre-pad to make room for possible pointer shift
s_lshl_b64 s[18:19], s[18:19], 1                   // tileStart (multiple bpe)
s_add_u32 s[sgprSrdA+0], s18, s[sgprSrdA+0]        // SRD base = Address+ tileStart0
s_addc_u32 s[sgprSrdA+1], s19, s[sgprSrdA+1]       // SRD base = Address+ tileStart1
s_branch label_StridedBatchedGemmLoadA_End
label_StridedBatchedGemmLoadA:  /// Computing the Batch Matrix's base address for Strided Batched GEMM
s_mul_hi_u32 s17, s[sgprStrideAK], s[sgprWorkGroup2] // Stride*WG
s_mul_i32 s16, s[sgprStrideAK], s[sgprWorkGroup2]  // Stride*WG
s_add_u32 s18, s18, s16                            // accum wg term to tilestart
s_addc_u32 s19, s19, s17                           // accum wg term to tilestart
s_lshl_b64 s[18:19], s[18:19], 1                   // tileStart (multiple bpe)
s_add_u32 s[sgprSrdA+0], s[sgprAddressA+0], s18    // SRD base = Address+ tileStart0
s_addc_u32 s[sgprSrdA+1], s[sgprAddressA+1], s19   // SRD base = Address+ tileStart1
label_StridedBatchedGemmLoadA_End:  /// End Computing the Batch Matrix's base address for Strided Batched
s_mov_b32 s[sgprSrdA+3], Srd127_96                 // Set bits 127_96 in SRD

/* global read addresses: addresses b */
/* max read offset = size[n] * stride[n-1] */
s_mul_hi_u32 s19, s[sgprWorkGroup1], 32            // WorkGroup[01] * MT
s_mul_i32 s18, s[sgprWorkGroup1], 32               // WorkGroup[01] * MT
s_and_b32 s16, s[sgprGSU], 0x8000                  // SCC = (GSUC == 1) ?
s_cbranch_scc1 label_GSUC_B                        // branch if GSUC == 1
s_mul_hi_u32 s17, 32, s[sgprGSUSumIdx]             // gsuOffset = DepthU*GSUSumIdx
s_mul_i32 s16, 32, s[sgprGSUSumIdx]                // gsuOffset = DepthU*GSUSumIdx
s_branch label_GSUC_B_End
label_GSUC_B:
s_lshr_b32 s[sgprLoopCounterL], s[sgprSizesSum], 5 // s[LoopCounterL] = s[sgprSizesSum] / 32
s_and_b32 s[sgprGSUSumIdx+1], s[sgprGSU], 0xfff    // Restore GSU
v_cvt_f32_u32 v12, s[sgprGSUSumIdx+1]              // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_rcp_iflag_f32 v12, v12                           // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_mov_b32 v13, 0x4f7ffffe                          // 2^32 - 512
v_mul_f32 v12, v13, v12                            // 2^32 / divisor
v_cvt_u32_f32 v12, v12                             // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_mul_lo_u32 v13, v12, s[sgprGSUSumIdx+1]          // refine 2^32 / divisor
v_sub_u32 v13, 0, v13                              // refine 2^32 / divisor
v_mul_hi_u32 v13, v12, v13                         // refine 2^32 / divisor
v_add_u32 v12, v12, v13                            // refine 2^32 / divisor
v_mul_hi_u32 v12, s[sgprLoopCounterL], v12         // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_mul_lo_u32 v13, v12, s[sgprGSUSumIdx+1]          // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_sub_u32 v13, s[sgprLoopCounterL], v13            // s[sgprGSUSumIdx+1] = s[sgprLoopCounterL] % s[sgprGSUSumIdx+1]
v_cmpx_ge_u32 exec, v13, s[sgprGSUSumIdx+1]        // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprGSUSumIdx+1]             // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v13, s[sgprGSUSumIdx+1]        // remainder >= divisor?
v_add_u32 v12, 1, v12                              // quotient + 1
v_sub_u32 v13, v13, s[sgprGSUSumIdx+1]             // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s[sgprLoopCounterL], v12       // quotient
v_readfirstlane_b32 s[sgprGSUSumIdx+1], v13        // remainder
s_mul_i32 s17, s[sgprLoopCounterL], s[sgprGSUSumIdx] // quotient*GSUSumIdx
s_add_u32 s16, 1, s[sgprLoopCounterL]              // quotient+1
s_add_u32 s17, s17, s[sgprGSUSumIdx+1]             // quotient*GSUSumIdx+remainder
s_mul_i32 s16, s16, s[sgprGSUSumIdx]               // (quotient+1)*GSUSumIdx
s_cmp_lt_u32 s[sgprGSUSumIdx], s[sgprGSUSumIdx+1]  // gsuSumIdx < numIterPerWgRemainder
s_cselect_b32 s16, s16, s17                        // (quotient+1)*GSUSumIdx if needed
s_mul_hi_u32 s17, s16, 32                          // gsuOffset = DepthU*accumulatedNumOfLoopCounterL
s_mul_i32 s16, s16, 32                             // gsuOffset = DepthU*accumulatedNumOfLoopCounterL
label_GSUC_B_End:
s_mul_hi_u32 s17, s16, s[sgprStrideBL]             // tlu=1, scaled unroll-offset by stride
s_mul_i32 s16, s16, s[sgprStrideBL]                // tlu=1, scaled unroll-offset by stride
s_add_u32 s18, s18, s16                            // accum GsuOffset term to tilestart
s_addc_u32 s19, s19, s17                           // accum GsuOffset term to tilestart
s_mov_b64 s[sgprShadowLimitB+0:sgprShadowLimitB+0+1], 1 // Init tensor size
s_sub_u32 s16, s[sgprSizeJ], 1                     // (size-1)
s_mul_hi_u32 s17, constStrideB1J, s16              // stride x (size-1)
s_mul_i32 s16, constStrideB1J, s16                 // stride x (size-1)
s_add_u32 s[sgprShadowLimitB+0], s[sgprShadowLimitB+0], s16 // sum tensor size
s_addc_u32 s[sgprShadowLimitB+1], s[sgprShadowLimitB+1], s17 // sum tensor size
s_sub_u32 s16, s[sgprSizeL], 1                     // (size-1)
s_mul_hi_u32 s17, s[sgprStrideBL], s16             // stride x (size-1)
s_mul_i32 s16, s[sgprStrideBL], s16                // stride x (size-1)
s_add_u32 s[sgprShadowLimitB+0], s[sgprShadowLimitB+0], s16 // sum tensor size
s_addc_u32 s[sgprShadowLimitB+1], s[sgprShadowLimitB+1], s17 // sum tensor size
s_sub_u32 s[sgprShadowLimitB+0], s[sgprShadowLimitB+0], s18 // sub tileStart
s_subb_u32 s[sgprShadowLimitB+1], s[sgprShadowLimitB+1], s19 // sub tileStart
s_lshl_b64 s[sgprShadowLimitB:sgprShadowLimitB+1], s[sgprShadowLimitB:sgprShadowLimitB+1], 1 // Set limit to use bytes (multiple bpe)
s_add_u32 s[sgprShadowLimitB+0], s[sgprShadowLimitB+0], 2 // extend limit for pre-pad
s_addc_u32 s[sgprShadowLimitB+1], s[sgprShadowLimitB+1], 0 // extend limit for pre-pad
s_cmp_eq_u32 s[sgprShadowLimitB+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdB+2], s[sgprShadowLimitB+0], BufferLimit // Move shadow to real if we are within 2^32
s_and_b32 s20, s[sgprArgType], 0xff                // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s20, 3                                // ArgType == 3 for General Batched GEMM
s_cbranch_scc0 label_StridedBatchedGemmLoadB
s_mul_i32 s16, 8, s[sgprWorkGroup2]                // Compute Offset into Pointer Array
s_cmp_eq_u32 s[sgprSizesSum], 0x0                  // Don't dereference Pointer array if SizesSum == 0
s_cbranch_scc1 label_StridedBatchedGemmLoadB_End
s_add_u32 s16, s16, s[sgprAddressB+0]              // Offsetting to the location [Lower half of address]
s_addc_u32 s17, s[sgprAddressB+1], 0               // Offsetting to the location [Higher half of address]
s_load_dwordx2 s[sgprSrdB:sgprSrdB+1], s[16:17], 0 // Load the Matrix Address in the Pointer Array
s_waitcnt lgkmcnt(0)                               // Wait for pointer-array SRD load before reusing base SGPR
s_load_dwordx2 s[16:17], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x94 // Load batchOffsetB from kernel args
s_waitcnt lgkmcnt(0)                               // Wait for Matrix Address and Batch Offset Loads
s_add_u32 s[sgprSrdB+0], s[sgprSrdB+0], s16        // Add batch offset to B address (low)
s_addc_u32 s[sgprSrdB+1], s[sgprSrdB+1], s17       // Add batch offset to B address (high)
s_sub_u32 s[sgprSrdB+0], s[sgprSrdB+0], 2          // pre-pad to make room for possible pointer shift
s_subb_u32 s[sgprSrdB+1], s[sgprSrdB+1], 0         // pre-pad to make room for possible pointer shift
s_lshl_b64 s[18:19], s[18:19], 1                   // tileStart (multiple bpe)
s_add_u32 s[sgprSrdB+0], s18, s[sgprSrdB+0]        // SRD base = Address+ tileStart0
s_addc_u32 s[sgprSrdB+1], s19, s[sgprSrdB+1]       // SRD base = Address+ tileStart1
s_branch label_StridedBatchedGemmLoadB_End
label_StridedBatchedGemmLoadB:  /// Computing the Batch Matrix's base address for Strided Batched GEMM
s_mul_hi_u32 s17, s[sgprStrideBK], s[sgprWorkGroup2] // Stride*WG
s_mul_i32 s16, s[sgprStrideBK], s[sgprWorkGroup2]  // Stride*WG
s_add_u32 s18, s18, s16                            // accum wg term to tilestart
s_addc_u32 s19, s19, s17                           // accum wg term to tilestart
s_lshl_b64 s[18:19], s[18:19], 1                   // tileStart (multiple bpe)
s_add_u32 s[sgprSrdB+0], s[sgprAddressB+0], s18    // SRD base = Address+ tileStart0
s_addc_u32 s[sgprSrdB+1], s[sgprAddressB+1], s19   // SRD base = Address+ tileStart1
label_StridedBatchedGemmLoadB_End:  /// End Computing the Batch Matrix's base address for Strided Batched
s_mov_b32 s[sgprSrdB+3], Srd127_96                 // Set bits 127_96 in SRD

/* global read addresses: final offsets a */
/* ============================================================= */
v_mul_lo_u32 v12, s[sgprStrideA0I], v[6]           // mul d1 lower
v_add_co_u32 v[vgprGlobalReadOffsetA+0+0], vcc, v[7], v[12+0] // accumulate K lower
v_add_u32 v[vgprGlobalReadOffsetA+0+0], 0x1, v[vgprGlobalReadOffsetA+0+0] // add prepad for pointer shift
v_lshlrev_b32 v[vgprGlobalReadOffsetA+0], 1, v[vgprGlobalReadOffsetA+0] //  (multiple bpe)
s_mul_i32 s[sgprScalarGlobalReadOffsetA+0], s[sgprStrideA0I], 8 // compute offset diff (scaled tileDim)
s_lshl_b32 s[sgprScalarGlobalReadOffsetA+0], s[sgprScalarGlobalReadOffsetA+0], 1 //  (multiple bpe)
s_mul_i32 s[sgprScalarGlobalReadOffsetA+1], s[sgprStrideA0I], 16 // compute offset diff (scaled tileDim)
s_lshl_b32 s[sgprScalarGlobalReadOffsetA+1], s[sgprScalarGlobalReadOffsetA+1], 1 //  (multiple bpe)
s_mul_i32 s[sgprScalarGlobalReadOffsetA+2], s[sgprStrideA0I], 24 // compute offset diff (scaled tileDim)
s_lshl_b32 s[sgprScalarGlobalReadOffsetA+2], s[sgprScalarGlobalReadOffsetA+2], 1 //  (multiple bpe)
/* ============================================================= */

/* global read addresses: final offsets b */
/* ============================================================= */
v_mul_lo_u32 v12, s[sgprStrideBL], v[9]            // mul d1 lower
v_add_co_u32 v[vgprGlobalReadOffsetB+0+0], vcc, v[8], v[12+0] // accumulate K lower
v_add_u32 v[vgprGlobalReadOffsetB+0+0], 0x1, v[vgprGlobalReadOffsetB+0+0] // add prepad for pointer shift
v_lshlrev_b32 v[vgprGlobalReadOffsetB+0], 1, v[vgprGlobalReadOffsetB+0] //  (multiple bpe)
s_mul_i32 s[sgprScalarGlobalReadOffsetB+0], s[sgprStrideBL], 8 // compute offset diff (scaled unrollDim)
s_lshl_b32 s[sgprScalarGlobalReadOffsetB+0], s[sgprScalarGlobalReadOffsetB+0], 1 //  (multiple bpe)
s_mul_i32 s[sgprScalarGlobalReadOffsetB+1], s[sgprStrideBL], 16 // compute offset diff (scaled unrollDim)
s_lshl_b32 s[sgprScalarGlobalReadOffsetB+1], s[sgprScalarGlobalReadOffsetB+1], 1 //  (multiple bpe)
s_mul_i32 s[sgprScalarGlobalReadOffsetB+2], s[sgprStrideBL], 24 // compute offset diff (scaled unrollDim)
s_lshl_b32 s[sgprScalarGlobalReadOffsetB+2], s[sgprScalarGlobalReadOffsetB+2], 1 //  (multiple bpe)
/* ============================================================= */

/* global read addresses: increments a */
s_and_b32 s17, s[sgprGSU], 0xfff                   // Restore GSU
s_mov_b32 s[sgprGlobalReadIncsA+0], 64             // GSU*DepthU*Bpe*MI_dim(1)
s_mul_i32 s17, s17, s[sgprGlobalReadIncsA+0]       // GSU*DepthU*Bpe*MI_dim(1)
s_and_b32 s16, s[sgprGSU], 0x8000                  // SCC = (GSUC == 1) ?
s_cselect_b32 s[sgprGlobalReadIncsA+0], s[sgprGlobalReadIncsA+0], s17 // incrA (unrollIdx)

/* global read addresses: increments b */
s_and_b32 s17, s[sgprGSU], 0xfff                   // Restore GSU
s_mov_b32 s[sgprGlobalReadIncsB+0], 64             // GSU*DepthU*Bpe*MI_dim(1)
s_mul_i32 s17, s17, s[sgprGlobalReadIncsB+0]       // GSU*DepthU*Bpe*MI_dim(1)
s_and_b32 s16, s[sgprGSU], 0x8000                  // SCC = (GSUC == 1) ?
s_cmov_b32 s17, 64                                 // DepthU*Bpe if GSUC = 1
s_mul_i32 s[sgprGlobalReadIncsB+0], s17, s[sgprStrideBL] // incrB unrollIdx)
/* declare loop num iterations */
s_lshr_b32 s[sgprLoopCounterL], s[sgprSizesSum+0], 5 // s[sgprLoopCounterL] = s[sgprSizesSum+0] / 32
s_and_b32 s16, s[sgprGSU], 0xfff                   // Restore GSU
s_cmp_eq_u32 s16, 1                                // GSU == 1 ?
s_cbranch_scc1 label_GSU_1                         // branch if GSU == 1
s_and_b32 s[sgprGSUSumIdx+1], s[sgprGSU], 0xfff    // Restore GSU
v_cvt_f32_u32 v6, s[sgprGSUSumIdx+1]               // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_rcp_iflag_f32 v6, v6                             // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_mov_b32 v7, 0x4f7ffffe                           // 2^32 - 512
v_mul_f32 v6, v7, v6                               // 2^32 / divisor
v_cvt_u32_f32 v6, v6                               // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_mul_lo_u32 v7, v6, s[sgprGSUSumIdx+1]            // refine 2^32 / divisor
v_sub_u32 v7, 0, v7                                // refine 2^32 / divisor
v_mul_hi_u32 v7, v6, v7                            // refine 2^32 / divisor
v_add_u32 v6, v6, v7                               // refine 2^32 / divisor
v_mul_hi_u32 v6, s[sgprLoopCounterL], v6           // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_mul_lo_u32 v7, v6, s[sgprGSUSumIdx+1]            // s[sgprLoopCounterL] = s[sgprLoopCounterL] / s[sgprGSUSumIdx+1]
v_sub_u32 v7, s[sgprLoopCounterL], v7              // s[sgprGSUSumIdx+1] = s[sgprLoopCounterL] % s[sgprGSUSumIdx+1]
v_cmpx_ge_u32 exec, v7, s[sgprGSUSumIdx+1]         // remainder >= divisor?
v_add_u32 v6, 1, v6                                // quotient + 1
v_sub_u32 v7, v7, s[sgprGSUSumIdx+1]               // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v7, s[sgprGSUSumIdx+1]         // remainder >= divisor?
v_add_u32 v6, 1, v6                                // quotient + 1
v_sub_u32 v7, v7, s[sgprGSUSumIdx+1]               // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s[sgprLoopCounterL], v6        // quotient
v_readfirstlane_b32 s[sgprGSUSumIdx+1], v7         // remainder
s_add_u32 s16, 1, s[sgprLoopCounterL]              // tmp<-numIterMyWg+1
s_cmp_lt_u32 s[sgprGSUSumIdx], s[sgprGSUSumIdx+1]  // gsuSumIdx < numIterPerWgRemainder
s_cmov_b32 s[sgprLoopCounterL], s16                // numIterMyWg++ if needed
label_GSU_1:
s_mov_b32 s[sgprOrigLoopCounter], s[sgprLoopCounterL] // copy loop counter
s_and_b32 s18, s[sgprStaggerU], 0x1f00
s_lshr_b32 s18, s18, 0x8
s_and_b32 s19, s[sgprStaggerU], 0xe000
s_and_b32 s16, s[sgprStaggerU], 0xff               // init staggerU
label_beginStaggerUIter:
s_lshl_b32 s17, s16, s18                           // shift by StaggerUStride
s_cmp_ge_u32 s[sgprOrigLoopCounter], s17           // loopCount >= current shift Count
s_cbranch_scc1 label_endStaggerUIter               // jump to end
s_lshr_b32 s16, s16, 1                             // step down to smaller stagger
s_branch label_beginStaggerUIter                   // jump to begin
label_endStaggerUIter:
s_sub_u32 s17, s16, 1                              // staggerU mask
s_cmp_ge_u32 s16, 1                                // if current staggerU >= 1
s_cselect_b32 s[sgprStaggerUIter], s17, 0          // set Mask
s_cmp_eq_u32 s19, 0x0
s_cbranch_scc0 label_StaggerUMapping
s_mov_b32 s16, s[sgprWorkGroup0]
s_branch label_staggerInputEnd
label_StaggerUMapping:
s_cmp_eq_u32 s19, 0x2000
s_cbranch_scc0 label_StaggerUMapping_1
s_mov_b32 s16, s[sgprWorkGroup1]
s_branch label_staggerInputEnd
label_StaggerUMapping_1:
s_cmp_eq_u32 s19, 0x4000
s_cbranch_scc0 label_StaggerUMapping_2
s_mov_b32 s16, -0x1
s_branch label_staggerInputEnd
label_StaggerUMapping_2:
s_cmp_eq_u32 s19, 0x6000
s_cbranch_scc0 label_StaggerUMapping_3
s_mul_i32 s17, s[sgprNumWorkGroups0], s[sgprWorkGroup1]
s_add_u32 s16, s16, s17
s_add_u32 s16, s16, s[sgprWorkGroup0]
s_branch label_staggerInputEnd
label_StaggerUMapping_3:
s_cmp_eq_u32 s19, 0x8000
s_cbranch_scc0 label_staggerInputEnd
s_mov_b32 s16, -0x1
s_branch label_staggerInputEnd
label_staggerInputEnd:
s_and_b32 s[sgprStaggerUIter], s[sgprStaggerUIter], s16 // Compute actual stagger start for this tile
s_lshl_b32 s[sgprStaggerUIter], s[sgprStaggerUIter], s18 // shift by StaggerUStride

/* addr += (StaggerUIter) * GlobalReadIncsA+0 */
s_mul_hi_u32 s17, s[sgprStaggerUIter], s[sgprGlobalReadIncsA+0] //  stagger byte offset
s_mul_i32 s16, s[sgprStaggerUIter], s[sgprGlobalReadIncsA+0] //  stagger byte offset
s_mul_hi_u32 s[sgprWrapUA+1], s[sgprLoopCounterL], s[sgprGlobalReadIncsA+0] // Number of bytes accessed by the unroll loop
s_mul_i32 s[sgprWrapUA+0], s[sgprLoopCounterL], s[sgprGlobalReadIncsA+0] // Number of bytes accessed by the unroll loop
s_sub_u32 s[sgprWrapUA+0], s[sgprGlobalReadIncsA+0], s[sgprWrapUA+0] // remove one iteration
s_subb_u32 s[sgprWrapUA+1], 0, s[sgprWrapUA+1]     // remove one iteration
s_add_u32 s[sgprSrdA+0], s[sgprSrdA+0], s16        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdA+1], s[sgprSrdA+1], s17       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitA+0], s[sgprShadowLimitA+0], s16 // limit -= inc)
s_subb_u32 s[sgprShadowLimitA+1], s[sgprShadowLimitA+1], s17 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitA+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdA+2], s[sgprShadowLimitA+0], BufferLimit // Move shadow to real if we are within 2^32

/* addr += (StaggerUIter) * GlobalReadIncsB+0 */
s_mul_hi_u32 s17, s[sgprStaggerUIter], s[sgprGlobalReadIncsB+0] //  stagger byte offset
s_mul_i32 s16, s[sgprStaggerUIter], s[sgprGlobalReadIncsB+0] //  stagger byte offset
s_mul_hi_u32 s[sgprWrapUB+1], s[sgprLoopCounterL], s[sgprGlobalReadIncsB+0] // Number of bytes accessed by the unroll loop
s_mul_i32 s[sgprWrapUB+0], s[sgprLoopCounterL], s[sgprGlobalReadIncsB+0] // Number of bytes accessed by the unroll loop
s_sub_u32 s[sgprWrapUB+0], s[sgprGlobalReadIncsB+0], s[sgprWrapUB+0] // remove one iteration
s_subb_u32 s[sgprWrapUB+1], 0, s[sgprWrapUB+1]     // remove one iteration
s_add_u32 s[sgprSrdB+0], s[sgprSrdB+0], s16        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdB+1], s[sgprSrdB+1], s17       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitB+0], s[sgprShadowLimitB+0], s16 // limit -= inc)
s_subb_u32 s[sgprShadowLimitB+1], s[sgprShadowLimitB+1], s17 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitB+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdB+2], s[sgprShadowLimitB+0], BufferLimit // Move shadow to real if we are within 2^32
s_add_u32 s[sgprStaggerUIter], s[sgprStaggerUIter], 2 // Subtract (PGR-1); StaggerUIter now contains target iteration to wrap
/* local read addresses: init pointers a */

/* localReadInitPointers */
/* local read addresses: init pointers b */

/* localReadInitPointers */

/* prefetch: global -> local */
s_cmp_eq_u32 s[sgprLoopCounterL], 0                // at last iteration?
s_setprio 0                                        // optimization store
s_cbranch_scc1 label_ShadowInitStart               // skip to ShadowInitStart iter b/c numIter==0
buffer_load_short_d16 v[vgprG2LA+0], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], 0 offen offset:0 // G -> Reg 0_0_0_0
buffer_load_short_d16_hi v[vgprG2LA+2], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+0] offen offset:0 // G -> Reg 0_0_1_0
buffer_load_short_d16 v[vgprG2LA+1], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+1] offen offset:0 // G -> Reg 0_0_2_0
buffer_load_short_d16_hi v[vgprG2LA+3], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+2] offen offset:0 // G -> Reg 0_0_3_0
buffer_load_short_d16 v[vgprG2LB+0], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], 0 offen offset:0 // G -> Reg 0_0_0_0
buffer_load_short_d16_hi v[vgprG2LB+2], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+0] offen offset:0 // G -> Reg 0_0_1_0
buffer_load_short_d16 v[vgprG2LB+1], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+1] offen offset:0 // G -> Reg 0_0_2_0
buffer_load_short_d16_hi v[vgprG2LB+3], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+2] offen offset:0 // G -> Reg 0_0_3_0

/* global read inc A loopL */
s_add_u32 s18, s[sgprLoopCounterL], 1              // remove pf(1)
s_cmp_eq_u32 s[sgprStaggerUIter], s18              // Is this wrapIter? (pf)
s_cselect_b32 s16, s[sgprWrapUA+0], s[sgprGlobalReadIncsA+0] // incLower <- ?
s_cselect_b32 s17, s[sgprWrapUA+1], 0              // incUpper <- ?
s_add_u32 s[sgprSrdA+0], s[sgprSrdA+0], s16        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdA+1], s[sgprSrdA+1], s17       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitA+0], s[sgprShadowLimitA+0], s16 // limit -= inc)
s_subb_u32 s[sgprShadowLimitA+1], s[sgprShadowLimitA+1], s17 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitA+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdA+2], s[sgprShadowLimitA+0], BufferLimit // Move shadow to real if we are within 2^32

/* global read inc B loopL */
s_add_u32 s18, s[sgprLoopCounterL], 1              // remove pf(1)
s_cmp_eq_u32 s[sgprStaggerUIter], s18              // Is this wrapIter? (pf)
s_cselect_b32 s16, s[sgprWrapUB+0], s[sgprGlobalReadIncsB+0] // incLower <- ?
s_cselect_b32 s17, s[sgprWrapUB+1], 0              // incUpper <- ?
s_add_u32 s[sgprSrdB+0], s[sgprSrdB+0], s16        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdB+1], s[sgprSrdB+1], s17       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitB+0], s[sgprShadowLimitB+0], s16 // limit -= inc)
s_subb_u32 s[sgprShadowLimitB+1], s[sgprShadowLimitB+1], s17 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitB+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdB+2], s[sgprShadowLimitB+0], BufferLimit // Move shadow to real if we are within 2^32

/******************************************/
/* End setupNewTile                       */
/******************************************/
label_ShadowInitStart:
s_nop 1                                            // alpha >= numSgprPreload, wait for kern args before
s_and_b32 s72, s[sgprGSU], 0xfff                   // Restore GSU
s_cmp_eq_u32 s72, 1                                // GSU == 1 ?
s_cbranch_scc1 label_ArgTypeCheckD                 // Handling General Batched GEMM SRD initialization
s_mov_b64 s[sgprSrdD+0:sgprSrdD+0+1], s[sgprAddressD+0:sgprAddressD+0+1] // init SRD base address
s_branch label_GeneralBatchedGemmSrdInitiationD_End // End of handling General Batched GEMM SRD initialization
label_ArgTypeCheckD:  /// Check if ArgType is for General Batched GEMM for D
s_and_b32 s72, s[sgprArgType], 0xff                // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s72, 3                                // ArgType == 3 for General Batched GEMM
s_cbranch_scc0 label_RegularSrdInitializationD
s_branch label_GeneralBatchedGemmSrdInitiationD    // General Batched GEMM, Srd initialized to 0
label_RegularSrdInitializationD:  /// Regular SRD initialization for non-General Batched GEMM for D
s_mov_b64 s[sgprSrdD+0:sgprSrdD+0+1], s[sgprAddressD+0:sgprAddressD+0+1] // init SRD base address
s_branch label_GeneralBatchedGemmSrdInitiationD_End
label_GeneralBatchedGemmSrdInitiationD:  /// Handling General Batched GEMM SRD initialization
s_mov_b64 s[sgprSrdD+0:sgprSrdD+0+1], 0            // init SRD to 0
label_GeneralBatchedGemmSrdInitiationD_End:  /// End of handling General Batched GEMM SRD initialization
s_mov_b32 s[sgprSrdD+2], BufferOOB
s_mov_b32 s[sgprSrdD+3], Srd127_96                 // Set bits 127_96 in post-loop SRD

s_and_b32 s72, s[sgprGSU], 0xfff                   // Restore GSU
s_cmp_eq_u32 s72, 1                                // GSU == 1 ?
s_cbranch_scc1 label_ArgTypeCheckC                 // Handling General Batched GEMM SRD initialization
s_mov_b64 s[sgprSrdC+0:sgprSrdC+0+1], s[sgprAddressC+0:sgprAddressC+0+1] // init SRD base address
s_branch label_GeneralBatchedGemmSrdInitiationC_End // End of handling General Batched GEMM SRD initialization
label_ArgTypeCheckC:  /// Check if ArgType is for General Batched GEMM for C
s_and_b32 s72, s[sgprArgType], 0xff                // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s72, 3                                // ArgType == 3 for General Batched GEMM
s_cbranch_scc0 label_RegularSrdInitializationC
s_branch label_GeneralBatchedGemmSrdInitiationC    // General Batched GEMM, Srd initialized to 0
label_RegularSrdInitializationC:  /// Regular SRD initialization for non-General Batched GEMM for C
s_mov_b64 s[sgprSrdC+0:sgprSrdC+0+1], s[sgprAddressC+0:sgprAddressC+0+1] // init SRD base address
s_branch label_GeneralBatchedGemmSrdInitiationC_End
label_GeneralBatchedGemmSrdInitiationC:  /// Handling General Batched GEMM SRD initialization
s_mov_b64 s[sgprSrdC+0:sgprSrdC+0+1], 0            // init SRD to 0
label_GeneralBatchedGemmSrdInitiationC_End:  /// End of handling General Batched GEMM SRD initialization
s_mov_b32 s[sgprSrdC+2], BufferOOB
s_mov_b32 s[sgprSrdC+3], Srd127_96                 // Set bits 127_96 in post-loop SRD


s_mul_i32 s74, MT1, s[sgprWorkGroup1]              // <- wg1*MT1
s_and_b32 s73, s[sgprGSU], 0xfff                   // Restore GSU
s_mul_hi_u32 s73, s74, s[sgprStrideC1J]            // ScaleC s74 by Stride
s_mul_i32 s72, s74, s[sgprStrideC1J]               // ScaleC s74 by Stride
s_lshl_b64 s[72:73], s[72:73], s[sgprGSULog2BpeC]  // scale by bpe
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s72        // add lo to SRD
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], s73       // add hi to SRD
s_and_b32 s73, s[sgprGSU], 0xfff                   // Restore GSU
s_mul_hi_u32 s73, s74, s[sgprStrideD1J]            // ScaleD s74 by Stride
s_mul_i32 s72, s74, s[sgprStrideD1J]               // ScaleD s74 by Stride
s_lshl_b64 s[72:73], s[72:73], s[sgprGSULog2BpeD]  // scale by bpe
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s72        // add lo to SRD
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], s73       // add hi to SRD

s_and_b32 s73, s[sgprGSU], 0xfff                   // Restore GSU
s_cmp_eq_u32 s73, 1                                // GSU == 1 ?
s_cbranch_scc0 label_StridedBatchedGemmLoadC
s_and_b32 s75, s[sgprArgType], 0xff                // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s75, 3                                // ArgType == 3 for General Batched GEMM
s_cbranch_scc1 label_GeneralBatchedGemmLoadC
label_StridedBatchedGemmLoadC:  /// Computing the Batch Matrix's base address for Strided Batched GEMM
s_mul_hi_u32 s73, s[sgprWorkGroup2], s[sgprStrideCK] // ScaleC s[sgprWorkGroup2] by Stride
s_mul_i32 s72, s[sgprWorkGroup2], s[sgprStrideCK]  // ScaleC s[sgprWorkGroup2] by Stride
s_lshl_b64 s[72:73], s[72:73], s[sgprGSULog2BpeC]  // scale by bpe
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s72        // add lo to SRD
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], s73       // add hi to SRD
s_branch label_GeneralBatchedGemmLoadC_End
label_GeneralBatchedGemmLoadC:  /// Computing the Batch Matrix's base address for General Batched GEMM
s_mul_i32 s72, 8, s[sgprWorkGroup2]                // Compute stride in bytes into Pointer Array
s_add_u32 s72, s72, s[sgprAddressC+0]              // Offsetting to the location [Lower half of address]
s_addc_u32 s73, s[sgprAddressC+1], 0               // Offsetting to the location [Higher half of address]
s_load_dwordx2 s[72:73], s[72:73], 0               // Load the Matrix Address in the Pointer Array
s_waitcnt lgkmcnt(0)                               // Wait for the Matrix Address Load from the Pointer Array
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s72        // Offsetting within the Batch Matrix [Lower half of address]
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], s73       // Offsetting within the Batch Matrix [Higher half of address]
s_load_dwordx2 s[72:73], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x84 // Load batchOffsetC from kernel args
s_waitcnt lgkmcnt(0)                               // Wait for Matrix Address and Batch Offset Loads
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s72        // Add matrix address to SRD (low)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], s73       // Add matrix address to SRD (high)
label_GeneralBatchedGemmLoadC_End:  /// End of label GeneralBatchedGemmLoadC
s_and_b32 s73, s[sgprGSU], 0xfff                   // Restore GSU
s_cmp_eq_u32 s73, 1                                // GSU == 1 ?
s_cbranch_scc0 label_StridedBatchedGemmLoadD
s_and_b32 s75, s[sgprArgType], 0xff                // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s75, 3                                // ArgType == 3 for General Batched GEMM
s_cbranch_scc1 label_GeneralBatchedGemmLoadD
label_StridedBatchedGemmLoadD:  /// Computing the Batch Matrix's base address for Strided Batched GEMM
s_mul_hi_u32 s73, s[sgprWorkGroup2], s[sgprStrideDK] // ScaleD s[sgprWorkGroup2] by Stride
s_mul_i32 s72, s[sgprWorkGroup2], s[sgprStrideDK]  // ScaleD s[sgprWorkGroup2] by Stride
s_lshl_b64 s[72:73], s[72:73], s[sgprGSULog2BpeD]  // scale by bpe
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s72        // add lo to SRD
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], s73       // add hi to SRD
s_branch label_GeneralBatchedGemmLoadD_End
label_GeneralBatchedGemmLoadD:  /// Computing the Batch Matrix's base address for General Batched GEMM
s_mul_i32 s72, 8, s[sgprWorkGroup2]                // Compute stride in bytes into Pointer Array
s_add_u32 s72, s72, s[sgprAddressD+0]              // Offsetting to the location [Lower half of address]
s_addc_u32 s73, s[sgprAddressD+1], 0               // Offsetting to the location [Higher half of address]
s_load_dwordx2 s[72:73], s[72:73], 0               // Load the Matrix Address in the Pointer Array
s_waitcnt lgkmcnt(0)                               // Wait for the Matrix Address Load from the Pointer Array
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s72        // Offsetting within the Batch Matrix [Lower half of address]
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], s73       // Offsetting within the Batch Matrix [Higher half of address]
s_load_dwordx2 s[72:73], s[sgprKernArgAddress:sgprKernArgAddress+1], 0x7c // Load batchOffsetD from kernel args
s_waitcnt lgkmcnt(0)                               // Wait for Matrix Address and Batch Offset Loads
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s72        // Add matrix address to SRD (low)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], s73       // Add matrix address to SRD (high)
label_GeneralBatchedGemmLoadD_End:  /// End of label GeneralBatchedGemmLoadD

s_and_b32 s72, s[sgprGSU], 0xfff                   // Restore GSU
s_cmp_eq_u32 s72, 1                                // GSU == 1 ?
s_cbranch_scc1 label_GSU_2                         // branch if GSU == 1
// GSU Output Buffer offset: Free0 + (Free1-1)*StrideC1J + (Free2-1)*StrideCK * GSUIdx * bpe%s
s_mul_hi_u32 s73, s[sgprSizesFree+0], s[sgprGSUSumIdx] // Free0
s_mul_i32 s72, s[sgprSizesFree+0], s[sgprGSUSumIdx] // Free0
s_sub_u32 s74, s[sgprSizesFree+1], 1               // Free1
s_mul_i32 s74, s74, s[sgprGSUSumIdx]               // Free1
s_mul_hi_u32 s75, s74, s[sgprStrideC1J]            // Free1
s_mul_i32 s74, s74, s[sgprStrideC1J]               // Free1
s_add_u32 s72, s72, s74                            // Free1
s_addc_u32 s73, s73, s75                           // Free1
s_sub_u32 s74, s[sgprSizesFree+2], 1               // Free2
s_mul_i32 s74, s74, s[sgprGSUSumIdx]               // Free2
s_mul_hi_u32 s75, s74, s[sgprStrideCK]             // Free2
s_mul_i32 s74, s74, s[sgprStrideCK]                // Free2
s_add_u32 s72, s72, s74                            // Free2
s_addc_u32 s73, s73, s75                           // Free2
s_lshl_b64 s[72:73], s[72:73], 2                   // scale by bpe
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s72        // add lo GSU offset to SRD
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], s73       // add hi GSU offset to SRD
label_GSU_2:
.set sgprGSULog2BpeC, UNDEF
.set sgprAddressC, UNDEF

/* initC: remove ValuC vgpr buffer [0...0) from pool */

/* initC: remove acc vgpr buffer [0...4) from pool */

/* initC: remove ValuA/B vgpr buffer [6...18) from pool */
v_accvgpr_write acc0, 0                            // initC
v_accvgpr_write acc1, 0                            // initC
v_accvgpr_write acc2, 0                            // initC
v_accvgpr_write acc3, 0                            // initC
s_cmp_eq_u32 s[sgprLoopCounterL], 0                // at last iteration?

/* after InitC, skip to end of prefetch last iter if numIter==0 */

/* label_PrefetchGlobalLastIterEnd */
s_cbranch_scc0 label_NoBranch_0                    // Only branch on scc1
s_getpc_b64 s[72:73]                               // addr of next instr
s_add_i32 s74, label_PrefetchGlobalLastIterEnd, 4  // target branch offset
s_add_u32 s72, s72, s74                            // add target branch offset
s_addc_u32 s73, s73, 0                             // add high and carry
s_setpc_b64 s[72:73]                               // branch to label_PrefetchGlobalLastIterEnd
label_NoBranch_0:
s_waitcnt vmcnt(0)                                 // wait for global read

/* local write a */
ds_write_b16 v[vgprLocalWriteAddrA+0], v[vgprG2LA+0] offset:0 // lwoA_0_0_0_0 = (0*LSCA)*(MT0I+PAD) + (0*LSPA) = 0 sync LDS0
ds_write_b16_d16_hi v[vgprLocalWriteAddrA+0], v[vgprG2LA+2] offset:544 // lwoA_0_0_1_0 = (0*LSCA)*(MT0I+PAD) + (1*LSPA) = 544 sync LDS0
ds_write_b16 v[vgprLocalWriteAddrA+0], v[vgprG2LA+1] offset:1088 // lwoA_0_0_2_0 = (0*LSCA)*(MT0I+PAD) + (2*LSPA) = 1088 sync LDS0
ds_write_b16_d16_hi v[vgprLocalWriteAddrA+0], v[vgprG2LA+3] offset:1632 // lwoA_0_0_3_0 = (0*LSCA)*(MT0I+PAD) + (3*LSPA) = 1632 sync LDS0

/* local write b */
ds_write_b16 v[vgprLocalWriteAddrB+0], v[vgprG2LB+0] offset:0 // lwoB_0_0_0_0 = (0*LSCB) + (0*LSPB)(*MT1J+PAD) = 0 sync LDS0
ds_write_b16_d16_hi v[vgprLocalWriteAddrB+0], v[vgprG2LB+2] offset:576 // lwoB_0_0_1_0 = (0*LSCB) + (1*LSPB)(*MT1J+PAD) = 576 sync LDS0
ds_write_b16 v[vgprLocalWriteAddrB+0], v[vgprG2LB+1] offset:1152 // lwoB_0_0_2_0 = (0*LSCB) + (2*LSPB)(*MT1J+PAD) = 1152 sync LDS0
ds_write_b16_d16_hi v[vgprLocalWriteAddrB+0], v[vgprG2LB+3] offset:1728 // lwoB_0_0_3_0 = (0*LSCB) + (3*LSPB)(*MT1J+PAD) = 1728 sync LDS0

/* local write swap a */
v_xor_b32 v[vgprLocalWriteAddrA], 0x2000, v[vgprLocalWriteAddrA] // swap Red Blk

/* local write swap b */
v_xor_b32 v[vgprLocalWriteAddrB], 0x2000, v[vgprLocalWriteAddrB] // swap Red Blk
s_cmp_eq_u32 s[sgprLoopCounterL], 0x1              // PGR=2 but only 1 loop
s_cbranch_scc1 label_skipPGR2_1                    // PGR=2 but only 1 loop
buffer_load_short_d16 v[vgprG2LA+0], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], 0 offen offset:0 // G -> Reg 0_0_0_0
buffer_load_short_d16_hi v[vgprG2LA+2], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+0] offen offset:0 // G -> Reg 0_0_1_0
buffer_load_short_d16 v[vgprG2LA+1], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+1] offen offset:0 // G -> Reg 0_0_2_0
buffer_load_short_d16_hi v[vgprG2LA+3], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+2] offen offset:0 // G -> Reg 0_0_3_0
buffer_load_short_d16 v[vgprG2LB+0], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], 0 offen offset:0 // G -> Reg 0_0_0_0
buffer_load_short_d16_hi v[vgprG2LB+2], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+0] offen offset:0 // G -> Reg 0_0_1_0
buffer_load_short_d16 v[vgprG2LB+1], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+1] offen offset:0 // G -> Reg 0_0_2_0
buffer_load_short_d16_hi v[vgprG2LB+3], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+2] offen offset:0 // G -> Reg 0_0_3_0
s_branch label_skipPGR2_2                          // jump to PGR=2 label
label_skipPGR2_1:
label_skipPGR2_2:
s_waitcnt lgkmcnt(0)                               // 0prefetch wait for local write
// Skip force waitcnt0
s_barrier                                          // LW to PLR, sync

/* local read prefetch a */
ds_read_b64 v[vgprValuA_X0_I0+0:vgprValuA_X0_I0+0+1], v[vgprLocalReadAddrA+0] offset:0 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=0 iui=0 sync LDS0

/* local read prefetch b */
ds_read_u16 v[vgprValuB_X0_I0+0], v[vgprLocalReadAddrB+0] offset:0 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X0_I0_D1+0], v[vgprLocalReadAddrB+0] offset:64 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=1 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X0_I0+1], v[vgprLocalReadAddrB+0] offset:128 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=2 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X0_I0_D1+1], v[vgprLocalReadAddrB+0] offset:192 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=3 oIdx=0 buffer=0 iui=0 sync LDS0

/* local read inc a */
/* N/A, lro->16 */
/* localReadDoCntA 1 localReadDoCntMXSA 0 localReadDoCntB 1 localReadDoCntMXSB 0 localReadDoCntM 0 */

/* local read inc b */
/* N/A, lro->512 */
/* localReadDoCntA 1 localReadDoCntMXSA 0 localReadDoCntB 1 localReadDoCntMXSB 0 localReadDoCntM 0 */

/******************************************/
/* Unrolled Loop(s) - Begin               */
/******************************************/
label_openLoopL:
s_cmp_eq_u32 s[sgprLoopCounterL], 0x1              // LoopCounterL == 1 (PGR>=2, not Suppress: single-loop -> toPGR1)
s_cbranch_scc1 label_toPGR1                        // PGR=2 but only 1 loop, toPGR1
s_cmp_le_u32 s[sgprLoopCounterL], 0x2              // LoopCounterL < EndCounter
s_cbranch_scc1 label_LoopEndL                      // do not enter LoopL
.align 16
label_LoopBeginL:

/******************************************/
/* Unrolled Loop 1/1 - Begin              */
/******************************************/

/* Begin Each Unroll: Check VGPR.checkin for INT8 LW */

/* iter 0 (reset local read pointers iteration)  (swap and reset local write pointers iteration)  (swap local read pointers iteration)  */
/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */
/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */
/*  mfmaIndex:0  */
ds_read_b64 v[vgprValuA_X1_I0+0:vgprValuA_X1_I0+0+1], v[vgprLocalReadAddrA+0] offset:32 // L -> Reg lro=16 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X1_I0+0], v[vgprLocalReadAddrB+0] offset:1152 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X1_I0_D1+0], v[vgprLocalReadAddrB+0] offset:1216 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=1 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X1_I0+1], v[vgprLocalReadAddrB+0] offset:1280 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=2 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X1_I0_D1+1], v[vgprLocalReadAddrB+0] offset:1344 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=3 oIdx=0 buffer=1 iui=0 sync LDS0

/* global read inc A loopL */
s_cmp_eq_u32 s[sgprLoopCounterL], s[sgprStaggerUIter] // Is this the wrapIter?
s_cselect_b32 s72, s[sgprWrapUA+0], s[sgprGlobalReadIncsA+0] // incLower <- ?
s_cselect_b32 s73, s[sgprWrapUA+1], 0              // incUpper <- ?
s_add_u32 s[sgprSrdA+0], s[sgprSrdA+0], s72        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdA+1], s[sgprSrdA+1], s73       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitA+0], s[sgprShadowLimitA+0], s72 // limit -= inc)
s_subb_u32 s[sgprShadowLimitA+1], s[sgprShadowLimitA+1], s73 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitA+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdA+2], s[sgprShadowLimitA+0], BufferLimit // Move shadow to real if we are within 2^32

/* global read inc B loopL */
s_cmp_eq_u32 s[sgprLoopCounterL], s[sgprStaggerUIter] // Is this the wrapIter?
s_cselect_b32 s72, s[sgprWrapUB+0], s[sgprGlobalReadIncsB+0] // incLower <- ?
s_cselect_b32 s73, s[sgprWrapUB+1], 0              // incUpper <- ?
s_add_u32 s[sgprSrdB+0], s[sgprSrdB+0], s72        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdB+1], s[sgprSrdB+1], s73       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitB+0], s[sgprShadowLimitB+0], s72 // limit -= inc)
s_subb_u32 s[sgprShadowLimitB+1], s[sgprShadowLimitB+1], s73 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitB+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdB+2], s[sgprShadowLimitB+0], BufferLimit // Move shadow to real if we are within 2^32
s_setprio 3                                        // store optimization
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(7)                                 // wait for global read before writing to local
ds_write_b16 v[vgprLocalWriteAddrA+0], v[vgprG2LA+0] offset:0 // lwoA_0_0_0_0 = (0*LSCA)*(MT0I+PAD) + (0*LSPA) = 0 sync LDS1
buffer_load_short_d16 v[vgprG2LA+0], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], 0 offen offset:0 // G -> Reg 0_0_0_0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(7)                                 // wait for global read before writing to local
ds_write_b16_d16_hi v[vgprLocalWriteAddrA+0], v[vgprG2LA+2] offset:544 // lwoA_0_0_1_0 = (0*LSCA)*(MT0I+PAD) + (1*LSPA) = 544 sync LDS1
buffer_load_short_d16_hi v[vgprG2LA+2], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+0] offen offset:0 // G -> Reg 0_0_1_0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(7)                                 // wait for global read before writing to local
ds_write_b16 v[vgprLocalWriteAddrA+0], v[vgprG2LA+1] offset:1088 // lwoA_0_0_2_0 = (0*LSCA)*(MT0I+PAD) + (2*LSPA) = 1088 sync LDS1
buffer_load_short_d16 v[vgprG2LA+1], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+1] offen offset:0 // G -> Reg 0_0_2_0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(7)                                 // wait for global read before writing to local
ds_write_b16_d16_hi v[vgprLocalWriteAddrA+0], v[vgprG2LA+3] offset:1632 // lwoA_0_0_3_0 = (0*LSCA)*(MT0I+PAD) + (3*LSPA) = 1632 sync LDS1
buffer_load_short_d16_hi v[vgprG2LA+3], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+2] offen offset:0 // G -> Reg 0_0_3_0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(7)                                 // wait for global read before writing to local
ds_write_b16 v[vgprLocalWriteAddrB+0], v[vgprG2LB+0] offset:0 // lwoB_0_0_0_0 = (0*LSCB) + (0*LSPB)(*MT1J+PAD) = 0 sync LDS1
buffer_load_short_d16 v[vgprG2LB+0], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], 0 offen offset:0 // G -> Reg 0_0_0_0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(7)                                 // wait for global read before writing to local
ds_write_b16_d16_hi v[vgprLocalWriteAddrB+0], v[vgprG2LB+2] offset:576 // lwoB_0_0_1_0 = (0*LSCB) + (1*LSPB)(*MT1J+PAD) = 576 sync LDS1
buffer_load_short_d16_hi v[vgprG2LB+2], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+0] offen offset:0 // G -> Reg 0_0_1_0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(7)                                 // wait for global read before writing to local
ds_write_b16 v[vgprLocalWriteAddrB+0], v[vgprG2LB+1] offset:1152 // lwoB_0_0_2_0 = (0*LSCB) + (2*LSPB)(*MT1J+PAD) = 1152 sync LDS1
buffer_load_short_d16 v[vgprG2LB+1], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+1] offen offset:0 // G -> Reg 0_0_2_0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(7)                                 // wait for global read before writing to local
ds_write_b16_d16_hi v[vgprLocalWriteAddrB+0], v[vgprG2LB+3] offset:1728 // lwoB_0_0_3_0 = (0*LSCB) + (3*LSPB)(*MT1J+PAD) = 1728 sync LDS1
buffer_load_short_d16_hi v[vgprG2LB+3], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+2] offen offset:0 // G -> Reg 0_0_3_0

/* local write swap offsets a */
v_xor_b32 v[vgprLocalWriteAddrA], 0x2000, v[vgprLocalWriteAddrA] // swap Red Blk

/* local write swap offsets b */
v_xor_b32 v[vgprLocalWriteAddrB], 0x2000, v[vgprLocalWriteAddrB] // swap Red Blk

/* local read swap offsets a */
v_xor_b32 v[vgprLocalReadAddrA], 0x2000, v[vgprLocalReadAddrA] // swap Red Blk

/* local read swap offsets b */
v_xor_b32 v[vgprLocalReadAddrB], 0x2000, v[vgprLocalReadAddrB] // swap Red Blk

/* local read init pointers a */

/* localReadInitPointers */

/* local read init pointers b */

/* localReadInitPointers */
s_waitcnt lgkmcnt(13)                              // wait for prior local read local write old=0, new=13 newLW=8 newLR=5 for iteration == 0
/* pack scheduling: packAIdx:0, packBIdx:2 */
v_or_b32 v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0_D1+0] // pack two half Vgpr to one Vgpr
v_or_b32 v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0_D1+1] // pack two half Vgpr to one Vgpr
s_nop 1                                            // VALU packing writes to be consumed by matrix instruction
v_mfma_f32_16x16x16_f16 acc[0:3], v[vgprValuB_X0_I0+0+0+0:vgprValuB_X0_I0+0+0+0+1], v[vgprValuA_X0_I0+0+0+0:vgprValuA_X0_I0+0+0+0+1], acc[0:3] // left value = acc[0+0:3+0]
s_setprio 0                                        // store optimization
/* numPrefetchIter=0 */
/* dataAtIterA=-1 numReadsIterA=1 skipReadsIterA=1 readsPerIterA=1 */
/* dataAtIterB=-1 numReadsIterB=1 skipReadsIterB=1 readsPerIterB=4 */

/* iter 1 */
/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */
/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */
/*  mfmaIndex:1  */
s_waitcnt lgkmcnt(0)                               // 3wait for local write
// Skip force waitcnt0
s_barrier                                          // PGR, and wait until LW done to sync
ds_read_b64 v[vgprValuA_X0_I0+0:vgprValuA_X0_I0+0+1], v[vgprLocalReadAddrA+0] offset:0 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=0 iui=0 sync LDS1
ds_read_u16 v[vgprValuB_X0_I0+0], v[vgprLocalReadAddrB+0] offset:0 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=0 iui=0 sync LDS1
ds_read_u16_d16_hi v[vgprValuB_X0_I0_D1+0], v[vgprLocalReadAddrB+0] offset:64 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=1 oIdx=0 buffer=0 iui=0 sync LDS1
ds_read_u16 v[vgprValuB_X0_I0+1], v[vgprLocalReadAddrB+0] offset:128 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=2 oIdx=0 buffer=0 iui=0 sync LDS1
ds_read_u16_d16_hi v[vgprValuB_X0_I0_D1+1], v[vgprLocalReadAddrB+0] offset:192 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=3 oIdx=0 buffer=0 iui=0 sync LDS1
s_waitcnt lgkmcnt(13)                              // wait for prior local read local write old=0, new=13 newLW=8 newLR=5
/* pack scheduling: packAIdx:0, packBIdx:2 */
v_or_b32 v[vgprValuB_X1_I0+0], v[vgprValuB_X1_I0+0], v[vgprValuB_X1_I0_D1+0] // pack two half Vgpr to one Vgpr
v_or_b32 v[vgprValuB_X1_I0+1], v[vgprValuB_X1_I0+1], v[vgprValuB_X1_I0_D1+1] // pack two half Vgpr to one Vgpr
s_nop 1                                            // VALU packing writes to be consumed by matrix instruction
v_mfma_f32_16x16x16_f16 acc[0:3], v[vgprValuB_X1_I0+0+0+0:vgprValuB_X1_I0+0+0+0+1], v[vgprValuA_X1_I0+0+0+0:vgprValuA_X1_I0+0+0+0+1], acc[0:3] // left value = acc[0+0:3+0]
s_setprio 0                                        // store optimization
/* numPrefetchIter=1 */
/* dataAtIterA=0 numReadsIterA=1 skipReadsIterA=1 readsPerIterA=1 */
/* dataAtIterB=0 numReadsIterB=1 skipReadsIterB=1 readsPerIterB=4 */

/******************************************/
/* Unrolled Loop - End                    */
/******************************************/

/* closeLoop loopL finalLoop=1 tailLoop=0 */
s_sub_u32 s[sgprLoopCounterL], s[sgprLoopCounterL], 1 // dec counterL
s_cmp_eq_i32 s[sgprLoopCounterL], 0x2              // counterL==2
s_cbranch_scc0 label_LoopBeginL                    // restart LoopL
label_LoopEndL:

/* Before NLL: Check VGPR.checkin for INT8 LW */

/******************************************/
/* Ord. NoGlobalLoadLoop_1 - Begin        */
/******************************************/

/* iter 0 (reset local read pointers iteration)  (swap and reset local write pointers iteration)  (swap local read pointers iteration)  */
/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */
/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */
/*  mfmaIndex:0  */
ds_read_b64 v[vgprValuA_X1_I0+0:vgprValuA_X1_I0+0+1], v[vgprLocalReadAddrA+0] offset:32 // L -> Reg lro=16 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=1 iui=0 sync LDS1
ds_read_u16 v[vgprValuB_X1_I0+0], v[vgprLocalReadAddrB+0] offset:1152 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=1 iui=0 sync LDS1
ds_read_u16_d16_hi v[vgprValuB_X1_I0_D1+0], v[vgprLocalReadAddrB+0] offset:1216 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=1 oIdx=0 buffer=1 iui=0 sync LDS1
ds_read_u16 v[vgprValuB_X1_I0+1], v[vgprLocalReadAddrB+0] offset:1280 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=2 oIdx=0 buffer=1 iui=0 sync LDS1
ds_read_u16_d16_hi v[vgprValuB_X1_I0_D1+1], v[vgprLocalReadAddrB+0] offset:1344 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=3 oIdx=0 buffer=1 iui=0 sync LDS1

/* Global Read IncA */

/* global read inc A loopL */
s_cmp_eq_u32 s[sgprLoopCounterL], s[sgprStaggerUIter] // Is this the wrapIter?
s_cselect_b32 s72, s[sgprWrapUA+0], s[sgprGlobalReadIncsA+0] // incLower <- ?
s_cselect_b32 s73, s[sgprWrapUA+1], 0              // incUpper <- ?
s_add_u32 s[sgprSrdA+0], s[sgprSrdA+0], s72        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdA+1], s[sgprSrdA+1], s73       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitA+0], s[sgprShadowLimitA+0], s72 // limit -= inc)
s_subb_u32 s[sgprShadowLimitA+1], s[sgprShadowLimitA+1], s73 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitA+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdA+2], s[sgprShadowLimitA+0], BufferLimit // Move shadow to real if we are within 2^32

/* Global Read IncB */

/* global read inc B loopL */
s_cmp_eq_u32 s[sgprLoopCounterL], s[sgprStaggerUIter] // Is this the wrapIter?
s_cselect_b32 s72, s[sgprWrapUB+0], s[sgprGlobalReadIncsB+0] // incLower <- ?
s_cselect_b32 s73, s[sgprWrapUB+1], 0              // incUpper <- ?
s_add_u32 s[sgprSrdB+0], s[sgprSrdB+0], s72        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdB+1], s[sgprSrdB+1], s73       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitB+0], s[sgprShadowLimitB+0], s72 // limit -= inc)
s_subb_u32 s[sgprShadowLimitB+1], s[sgprShadowLimitB+1], s73 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitB+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdB+2], s[sgprShadowLimitB+0], BufferLimit // Move shadow to real if we are within 2^32
s_setprio 3                                        // store optimization
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(7)                                 // wait for global read before writing to local
ds_write_b16 v[vgprLocalWriteAddrA+0], v[vgprG2LA+0] offset:0 // lwoA_0_0_0_0 = (0*LSCA)*(MT0I+PAD) + (0*LSPA) = 0 sync LDS0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(6)                                 // wait for global read before writing to local
ds_write_b16_d16_hi v[vgprLocalWriteAddrA+0], v[vgprG2LA+2] offset:544 // lwoA_0_0_1_0 = (0*LSCA)*(MT0I+PAD) + (1*LSPA) = 544 sync LDS0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(5)                                 // wait for global read before writing to local
ds_write_b16 v[vgprLocalWriteAddrA+0], v[vgprG2LA+1] offset:1088 // lwoA_0_0_2_0 = (0*LSCA)*(MT0I+PAD) + (2*LSPA) = 1088 sync LDS0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(4)                                 // wait for global read before writing to local
ds_write_b16_d16_hi v[vgprLocalWriteAddrA+0], v[vgprG2LA+3] offset:1632 // lwoA_0_0_3_0 = (0*LSCA)*(MT0I+PAD) + (3*LSPA) = 1632 sync LDS0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(3)                                 // wait for global read before writing to local
ds_write_b16 v[vgprLocalWriteAddrB+0], v[vgprG2LB+0] offset:0 // lwoB_0_0_0_0 = (0*LSCB) + (0*LSPB)(*MT1J+PAD) = 0 sync LDS0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(2)                                 // wait for global read before writing to local
ds_write_b16_d16_hi v[vgprLocalWriteAddrB+0], v[vgprG2LB+2] offset:576 // lwoB_0_0_1_0 = (0*LSCB) + (1*LSPB)(*MT1J+PAD) = 576 sync LDS0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(1)                                 // wait for global read before writing to local
ds_write_b16 v[vgprLocalWriteAddrB+0], v[vgprG2LB+1] offset:1152 // lwoB_0_0_2_0 = (0*LSCB) + (2*LSPB)(*MT1J+PAD) = 1152 sync LDS0
/* sched write - iter 0 writesPerItem=1 */
s_waitcnt vmcnt(0)                                 // wait for global read before writing to local
ds_write_b16_d16_hi v[vgprLocalWriteAddrB+0], v[vgprG2LB+3] offset:1728 // lwoB_0_0_3_0 = (0*LSCB) + (3*LSPB)(*MT1J+PAD) = 1728 sync LDS0

/* local write swap offsets a */
v_xor_b32 v[vgprLocalWriteAddrA], 0x2000, v[vgprLocalWriteAddrA] // swap Red Blk

/* local write swap offsets b */
v_xor_b32 v[vgprLocalWriteAddrB], 0x2000, v[vgprLocalWriteAddrB] // swap Red Blk

/* local read swap offsets a */
v_xor_b32 v[vgprLocalReadAddrA], 0x2000, v[vgprLocalReadAddrA] // swap Red Blk

/* local read swap offsets b */
v_xor_b32 v[vgprLocalReadAddrB], 0x2000, v[vgprLocalReadAddrB] // swap Red Blk

/* local read init pointers a */

/* localReadInitPointers */

/* local read init pointers b */

/* localReadInitPointers */
s_waitcnt lgkmcnt(13)                              // wait for prior local read local write old=0, new=13 newLW=8 newLR=5 for iteration == 0
/* pack scheduling: packAIdx:0, packBIdx:2 */
v_or_b32 v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0_D1+0] // pack two half Vgpr to one Vgpr
v_or_b32 v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0_D1+1] // pack two half Vgpr to one Vgpr
s_nop 1                                            // VALU packing writes to be consumed by matrix instruction
v_mfma_f32_16x16x16_f16 acc[0:3], v[vgprValuB_X0_I0+0+0+0:vgprValuB_X0_I0+0+0+0+1], v[vgprValuA_X0_I0+0+0+0:vgprValuA_X0_I0+0+0+0+1], acc[0:3] // left value = acc[0+0:3+0]
s_setprio 0                                        // store optimization
/* numPrefetchIter=0 */
/* dataAtIterA=-1 numReadsIterA=1 skipReadsIterA=1 readsPerIterA=1 */
/* dataAtIterB=-1 numReadsIterB=1 skipReadsIterB=1 readsPerIterB=4 */

/* iter 1 */
/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */
/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */
/*  mfmaIndex:1  */
s_waitcnt lgkmcnt(0)                               // 3wait for local write
// Skip force waitcnt0
s_barrier                                          // noLoadLoop sync
ds_read_b64 v[vgprValuA_X0_I0+0:vgprValuA_X0_I0+0+1], v[vgprLocalReadAddrA+0] offset:0 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X0_I0+0], v[vgprLocalReadAddrB+0] offset:0 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X0_I0_D1+0], v[vgprLocalReadAddrB+0] offset:64 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=1 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X0_I0+1], v[vgprLocalReadAddrB+0] offset:128 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=2 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X0_I0_D1+1], v[vgprLocalReadAddrB+0] offset:192 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=3 oIdx=0 buffer=0 iui=0 sync LDS0
s_waitcnt lgkmcnt(13)                              // wait for prior local read local write old=0, new=13 newLW=8 newLR=5
/* pack scheduling: packAIdx:0, packBIdx:2 */
v_or_b32 v[vgprValuB_X1_I0+0], v[vgprValuB_X1_I0+0], v[vgprValuB_X1_I0_D1+0] // pack two half Vgpr to one Vgpr
v_or_b32 v[vgprValuB_X1_I0+1], v[vgprValuB_X1_I0+1], v[vgprValuB_X1_I0_D1+1] // pack two half Vgpr to one Vgpr
s_nop 1                                            // VALU packing writes to be consumed by matrix instruction
v_mfma_f32_16x16x16_f16 acc[0:3], v[vgprValuB_X1_I0+0+0+0:vgprValuB_X1_I0+0+0+0+1], v[vgprValuA_X1_I0+0+0+0:vgprValuA_X1_I0+0+0+0+1], acc[0:3] // left value = acc[0+0:3+0]
s_setprio 0                                        // store optimization
/* numPrefetchIter=1 */
/* dataAtIterA=0 numReadsIterA=1 skipReadsIterA=1 readsPerIterA=1 */
/* dataAtIterB=0 numReadsIterB=1 skipReadsIterB=1 readsPerIterB=4 */
label_toPGR1:
s_and_b32 s8, s[sgprGSU], 0xfff                    // Restore GSU
s_cmp_eq_u32 s8, 1                                 // GSU == 1 ?
s_cbranch_scc0 label_GSU_3                         // branch if GSU != 1

/******************************************/
/* Opt. NoLoadLoop - Begin                */
/******************************************/
s_cmpk_eq_u32 s[sgprBeta], 0                       // Beta == 0
s_cbranch_scc0 label_OptNLL_End                    // Branch if Beta is not zero

s_cmp_eq_u32 s[sgprAlpha], 1.0                     // Alpha == 1.0 ?
s_cbranch_scc0 label_OptNLL_End                    // branch if alpha != 1


/* Edge/NonEdge store path check (M): Size % 32 > 0 -> Edge store; else -> NonEdge store */
s_and_b32 s72, 31, s[sgprSizeI]                    // s72 = s[sgprSizeI] % 32
s_add_u32 s73, -0x1, s[sgprNumWorkGroups0]
s_cmp_ge_u32 s[sgprWorkGroup0], s73                // wg0 >= nwg0-1 ?
s_cselect_b32 s72, s72, 0                          // set rem
s_cmpk_gt_u32 s72, 0                               // rem > 0
s_cbranch_scc1 label_OptNLL_End                    // jump if edges required

/* Edge/NonEdge store path check (N (isSize1)): Size % 32 > 0 -> Edge store; else -> NonEdge store */
s_and_b32 s72, 31, s[sgprSizeJ]                    // s72 = s[sgprSizeJ] % 32
s_add_u32 s73, -0x1, s[sgprNumWorkGroups1]
s_cmp_ge_u32 s[sgprWorkGroup1], s73                // wg1 >= nwg1-1
s_cselect_b32 s72, s72, 0                          // set rem
s_cmpk_gt_u32 s72, 0                               // rem > 0
s_cbranch_scc1 label_OptNLL_End                    // jump if edges required

s_and_b32 s73, 31, s[sgprSizesSum+0]               // s73 = s[sgprSizesSum+0] % 32
s_cmp_eq_u32 s73, 0                                // numIterL == 0
s_cbranch_scc0 label_OptNLL_End                    // skip if tail loop required

/* iter 0 (last unrolled loop) */
/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */
/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */
/*  mfmaIndex:0  */
ds_read_b64 v[vgprValuA_X1_I0+0:vgprValuA_X1_I0+0+1], v[vgprLocalReadAddrA+0] offset:32 // L -> Reg lro=16 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X1_I0+0], v[vgprLocalReadAddrB+0] offset:1152 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X1_I0_D1+0], v[vgprLocalReadAddrB+0] offset:1216 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=1 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X1_I0+1], v[vgprLocalReadAddrB+0] offset:1280 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=2 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X1_I0_D1+1], v[vgprLocalReadAddrB+0] offset:1344 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=3 oIdx=0 buffer=1 iui=0 sync LDS0
s_setprio 3                                        // store optimization
s_waitcnt lgkmcnt(5)                               // wait for prior local read local write old=0, new=5 newLW=0 newLR=5 for iteration == 0
/* pack scheduling: packAIdx:0, packBIdx:2 */
v_or_b32 v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0_D1+0] // pack two half Vgpr to one Vgpr
v_or_b32 v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0_D1+1] // pack two half Vgpr to one Vgpr
s_nop 1                                            // VALU packing writes to be consumed by matrix instruction
v_mfma_f32_16x16x16_f16 acc[0:3], v[vgprValuB_X0_I0+0+0+0:vgprValuB_X0_I0+0+0+0+1], v[vgprValuA_X0_I0+0+0+0:vgprValuA_X0_I0+0+0+0+1], acc[0:3] // left value = acc[0+0:3+0]
s_setprio 0                                        // store optimization
/* numPrefetchIter=0 */
/* dataAtIterA=-1 numReadsIterA=1 skipReadsIterA=1 readsPerIterA=1 */
/* dataAtIterB=-1 numReadsIterB=1 skipReadsIterB=1 readsPerIterB=4 */

/* iter 1 (last unrolled loop) */
/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */
/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */
/*  mfmaIndex:1  */
s_waitcnt lgkmcnt(0)                               // wait for prior local read local write old=0, new=0 newLW=0 newLR=0
/* pack scheduling: packAIdx:0, packBIdx:2 */
v_or_b32 v[vgprValuB_X1_I0+0], v[vgprValuB_X1_I0+0], v[vgprValuB_X1_I0_D1+0] // pack two half Vgpr to one Vgpr
v_or_b32 v[vgprValuB_X1_I0+1], v[vgprValuB_X1_I0+1], v[vgprValuB_X1_I0_D1+1] // pack two half Vgpr to one Vgpr
s_nop 1                                            // VALU packing writes to be consumed by matrix instruction
v_mfma_f32_16x16x16_f16 acc[0:3], v[vgprValuB_X1_I0+0+0+0:vgprValuB_X1_I0+0+0+0+1], v[vgprValuA_X1_I0+0+0+0:vgprValuA_X1_I0+0+0+0+1], acc[0:3] // left value = acc[0+0:3+0]
/* numPrefetchIter=0 */
/* dataAtIterA=0 numReadsIterA=1 skipReadsIterA=0 readsPerIterA=1 */
/* dataAtIterB=0 numReadsIterB=1 skipReadsIterB=0 readsPerIterB=4 */
label_toPGR1end_OptNLL:
/* Stores for OptNLL */
label_Summation_End_OptNLL:
s_setprio 0                                        // optimization store
/* endSummation: add vgpr [0...26) to pool */
/* load store sgprs */
.set sgprAddressScaleAlphaVec, 48
.set sgprAddressBias, 50
.set sgprBiasType, 52
.set sgprBiasStride, 53
.set sgpractivationAlpha, 54
.set sgpractivationBeta, 55
.set sgprActivationType, 56
/* Check if custom structure pointer is null */
s_and_b32 s8, s[sgprArgType], 0xff                 // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s8, 2                                 // ArgType == 2 ?
s_cbranch_scc1 label_LoadExternalEpilogueStruct    // branch if ArgType == 2
s_load_dwordx8 s[48:55], s[sgprKernArgAddress:sgprKernArgAddress+1], 88 // 88
s_load_dword s56, s[sgprKernArgAddress:sgprKernArgAddress+1], 120 // 120
s_branch label_LoadExternalEpilogueStructEnd
label_LoadExternalEpilogueStruct:
s_load_dwordx4 s[48:51], s[sgprKernArgAddress:sgprKernArgAddress+1], 144 // 144
s_load_dwordx2 s[52:53], s[sgprKernArgAddress:sgprKernArgAddress+1], 160 // 160
s_load_dwordx2 s[54:55], s[sgprKernArgAddress:sgprKernArgAddress+1], 184 // 184
s_load_dword s56, s[sgprKernArgAddress:sgprKernArgAddress+1], 192 // 192
label_LoadExternalEpilogueStructEnd:
.set sgprSrdScaleAlphaVec, 28
.set sgprSrdBias, 32

/* Mapping of Acc register -> C Vgpr register */
/* computeStoreVgprs */
v_lshrrev_b32 v4, 6, v[vgprSerial]                 // 4 = Serial / 64
v_lshrrev_b32 v5, 1, v4                            // 5 = 4 / 2
v_mul_lo_u32 v5, 0x10, v5                          // wave coordination offset 1
v_and_b32 v1, 63, v[vgprSerial]                    // v1 = v[vgprSerial] % 64
v_lshrrev_b32 v1, 4, v1                            // 1 = 1 / 16
v_lshlrev_b32 v1, 2, v1                            // thread0 * continuous_output
v_add_lshl_u32 v1, v5, v1, 0                       // coordination 1 = vwB *(wave_id1 + tid1)
v_mul_lo_u32 v2, v1, s[sgprStrideC1J]              //  offset 1
v_mul_lo_u32 v3, v1, s[sgprStrideD1J]              //  offset 1
v_and_b32 v0, 1, v4                                // v0 = v4 % 2
v_mul_lo_u32 v0, 0x10, v0                          // wave coordination offset 0
v_and_b32 v5, 15, v[vgprSerial]                    // v5 = v[vgprSerial] % 16
v_add_lshl_u32 v0, v5, v0, 0                       // coordination 0 = vwA * (wave_id0 + tid0)
s_mul_i32 s8, 32, s[sgprWorkGroup0]                // wgp0 * MT0
v_add_u32 v0, s8, v0                               // coord 0 = (tid0/MI_m)*4 + waveG0*MIB_m + MT0*SG0
s_mul_i32 s8, 32, s[sgprWorkGroup1]                // wgp1 * MT1
v_add_u32 v1, s8, v1                               // coord 1 = (tid0%MI_m) + waveG1*MIB_n + MT1*SG1

/******************************************/
/* Global Write Elements                  */
/******************************************/
s_waitcnt lgkmcnt(0)                               // wait for 36 bytes of kern args.
s_mov_b64 s[sgprSrdScaleAlphaVec+0:sgprSrdScaleAlphaVec+0+1], s[sgprAddressScaleAlphaVec+0:sgprAddressScaleAlphaVec+0+1] // init SRD base address
s_mov_b32 s[sgprSrdScaleAlphaVec+3], Srd127_96     // Set bits 127_96 in post-loop SRD
s_cmp_eq_u64 s[sgprAddressScaleAlphaVec+0:sgprAddressScaleAlphaVec+0+1], 0 // AddressScaleAlphaVec == 0 (null) ?
s_cselect_b32 s[sgprSrdScaleAlphaVec+2], 0, s[sgprSizeI] // num_records = (Address == 0) ? 0 : len

s_mul_i32 s[sgprSrdScaleAlphaVec+2], 0x4, s[sgprSrdScaleAlphaVec+2] // ScaleAlphaVec scaled by BPE
s_add_u32 s8, s[sgprWorkGroup2], 0x1
s_mul_i32 s8, s[sgprBiasStride], s8                // stride * (wg+1)
s_cmp_eq_u32 s8, 0                                 // bias stride = 0?
s_cselect_b32 s8, s[sgprSizeI], s8
s_mov_b64 s[sgprSrdBias+0:sgprSrdBias+0+1], s[sgprAddressBias+0:sgprAddressBias+0+1] // init SRD base address
s_mov_b32 s[sgprSrdBias+3], Srd127_96              // Set bits 127_96 in post-loop SRD
s_cmp_eq_u64 s[sgprAddressBias+0:sgprAddressBias+0+1], 0 // AddressBias == 0 (null) ?
s_cselect_b32 s[sgprSrdBias+2], 0, s8              // num_records = (Address == 0) ? 0 : len

label_Load_Biasf32_0:
s_cmpk_lg_u32 s[sgprBiasType], 0                   // BiasType != 0
s_cbranch_scc1 label_Load_Biasf16_0                // Branch if true

/******************************************/
/* Read vector to LDS                     */
/******************************************/
s_mul_i32 s8, 32, s[sgprWorkGroup0]                // wgp0 * MT0
v_add_u32 v8, s8, v[vgprSerial]                    // coord 0 = wgp0 * MT0 + thread offset
s_mul_i32 s[sgprSrdBias+2], 0x4, s[sgprSrdBias+2]  // scaled by BPE
s_mul_i32 s8, s[sgprBiasStride], s[sgprWorkGroup2] // Stride * WG
v_add_u32 v6, s8, v8                               // coord 0 = wgp0 * MT0 + thread offset + Stride * WG
v_lshlrev_b32 v6, 0x2, v6                          // Global bias address scaled by BPE
v_lshlrev_b32 v7, 0x2, v8                          // Global scaleAlpha address scaled by BPE
s_mul_i32 s8, 32, s[sgprWorkGroup1]                // wgp1 * MT1
v_add_u32 v8, s8, v[vgprSerial]                    // coord 1 = wgp1 * MT1 + thread offset
buffer_load_dword v4, v6, s[sgprSrdBias:sgprSrdBias+3], 0 offen offset:0 // Load Bias
buffer_load_dword v5, v7, s[sgprSrdScaleAlphaVec:sgprSrdScaleAlphaVec+3], 0 offen offset:0 // Load ScaleAlphaVec
v_lshlrev_b32 v8, 0x2, v[vgprSerial]               // Local address scaled by BPE
s_barrier                                          // wait for all global loads.
s_waitcnt vmcnt(1)                                 // wait for global load
ds_write_b32 v8, v4 offset:0                       // store bias
v_cmp_gt_u32 s[sgprAddressScaleAlphaVec:sgprAddressScaleAlphaVec+1], s[sgprSrdScaleAlphaVec+2], 0 //  == 0 ?
s_waitcnt vmcnt(0)                                 // wait for global load
v_cndmask_b32 v5, 1.0, v5, s[sgprAddressScaleAlphaVec:sgprAddressScaleAlphaVec+1] // 1. mul 1 if 0
ds_write_b32 v8, v5 offset:1024                    // store scaleAlpha
s_branch label_Load_Bias_End                       // Branch to load bias end
label_Load_Biasf16_0:
s_cmpk_lg_u32 s[sgprBiasType], 4                   // BiasType != 4
s_cbranch_scc1 label_Load_Bias_End                 // Branch if true

/******************************************/
/* Read vector to LDS                     */
/******************************************/
s_mul_i32 s8, 32, s[sgprWorkGroup0]                // wgp0 * MT0
v_add_u32 v8, s8, v[vgprSerial]                    // coord 0 = wgp0 * MT0 + thread offset
s_mul_i32 s[sgprSrdBias+2], 0x2, s[sgprSrdBias+2]  // scaled by BPE
s_mul_i32 s8, s[sgprBiasStride], s[sgprWorkGroup2] // Stride * WG
v_add_u32 v6, s8, v8                               // coord 0 = wgp0 * MT0 + thread offset + Stride * WG
v_lshlrev_b32 v6, 0x1, v6                          // Global bias address scaled by BPE
v_lshlrev_b32 v7, 0x2, v8                          // Global scaleAlpha address scaled by BPE
s_mul_i32 s8, 32, s[sgprWorkGroup1]                // wgp1 * MT1
v_add_u32 v8, s8, v[vgprSerial]                    // coord 1 = wgp1 * MT1 + thread offset
buffer_load_short_d16 v4, v6, s[sgprSrdBias:sgprSrdBias+3], 0 offen offset:0 // Load Bias
buffer_load_dword v5, v7, s[sgprSrdScaleAlphaVec:sgprSrdScaleAlphaVec+3], 0 offen offset:0 // Load ScaleAlphaVec
v_lshlrev_b32 v8, 0x2, v[vgprSerial]               // Local address scaled by BPE
s_barrier                                          // wait for all global loads.
s_waitcnt vmcnt(1)                                 // wait for global load
v_cvt_f32_f16 v4, v4 src0_sel:WORD_0               // convert to FP32
ds_write_b32 v8, v4 offset:0                       // store bias
v_cmp_gt_u32 s[sgprAddressScaleAlphaVec:sgprAddressScaleAlphaVec+1], s[sgprSrdScaleAlphaVec+2], 0 //  == 0 ?
s_waitcnt vmcnt(0)                                 // wait for global load
v_cndmask_b32 v5, 1.0, v5, s[sgprAddressScaleAlphaVec:sgprAddressScaleAlphaVec+1] // 1. mul 1 if 0
ds_write_b32 v8, v5 offset:1024                    // store scaleAlpha
s_branch label_Load_Bias_End                       // Branch to load bias end
label_Load_Bias_End:
.set sgprAddressScaleAlphaVec, UNDEF
.set sgprSrdScaleAlphaVec, UNDEF
label_GW_B0_OptNLL_MB:
label_GW_B0_FD0_OptNLL_MB:
label_GW_B0_FD0_VW1_OptNLL_MB_Then:

/* edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=2 */
s_cmpk_eq_u32 s[sgprActivationType], 0             // activationType == 0
s_cbranch_scc1 label_Activation_None               // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 3             // activationType == 3
s_cbranch_scc1 label_Activation_Gelu               // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 5             // activationType == 5
s_cbranch_scc1 label_Activation_Relu               // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 6             // activationType == 6
s_cbranch_scc1 label_Activation_Sigmoid            // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 11            // activationType == 11
s_cbranch_scc1 label_Activation_Silu               // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 13            // activationType == 13
s_cbranch_scc1 label_Activation_Clamp              // Branch if true
label_Activation_None:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End
label_Activation_Gelu:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+10]          // k1 * x
v_fma_f32 v4, v[vgprValuC+10], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+10], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+11]          // k1 * x
v_fma_f32 v4, v[vgprValuC+11], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+11], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+10]          // k1 * x
v_fma_f32 v4, v[vgprValuC+10], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+10], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+11]          // k1 * x
v_fma_f32 v4, v[vgprValuC+11], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+11], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End
label_Activation_Relu:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_max_f32 v[vgprValuC+10], v[vgprValuC+10], 0      // x = max(0, x)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_max_f32 v[vgprValuC+11], v[vgprValuC+11], 0      // x = max(0, x)
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_max_f32 v[vgprValuC+10], v[vgprValuC+10], 0      // x = max(0, x)
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_max_f32 v[vgprValuC+11], v[vgprValuC+11], 0      // x = max(0, x)
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End
label_Activation_Sigmoid:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v[vgprValuC+10], 0xbfb8aa3b, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+10], v[vgprValuC+10]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+10], 1.0, v[vgprValuC+10]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+10], v[vgprValuC+10]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v[vgprValuC+11], 0xbfb8aa3b, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+11], v[vgprValuC+11]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+11], 1.0, v[vgprValuC+11]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+11], v[vgprValuC+11]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v[vgprValuC+10], 0xbfb8aa3b, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+10], v[vgprValuC+10]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+10], 1.0, v[vgprValuC+10]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+10], v[vgprValuC+10]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v[vgprValuC+11], 0xbfb8aa3b, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+11], v[vgprValuC+11]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+11], 1.0, v[vgprValuC+11]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+11], v[vgprValuC+11]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End
label_Activation_Silu:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+10], v[vgprValuC+10], v4     // x / (1 + exp(-x))
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+11], v[vgprValuC+11], v4     // x / (1 + exp(-x))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+10], v[vgprValuC+10], v4     // x / (1 + exp(-x))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+11], v[vgprValuC+11], v4     // x / (1 + exp(-x))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End
label_Activation_Clamp:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_min_f32 v[vgprValuC+10], s[sgpractivationBeta], v[vgprValuC+10] // min(x, beta)
v_max_f32 v[vgprValuC+10], s[sgpractivationAlpha], v[vgprValuC+10] // max(alpha, min(x, beta))
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_min_f32 v[vgprValuC+11], s[sgpractivationBeta], v[vgprValuC+11] // min(x, beta)
v_max_f32 v[vgprValuC+11], s[sgpractivationAlpha], v[vgprValuC+11] // max(alpha, min(x, beta))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_min_f32 v[vgprValuC+10], s[sgpractivationBeta], v[vgprValuC+10] // min(x, beta)
v_max_f32 v[vgprValuC+10], s[sgpractivationAlpha], v[vgprValuC+10] // max(alpha, min(x, beta))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_min_f32 v[vgprValuC+11], s[sgpractivationBeta], v[vgprValuC+11] // min(x, beta)
v_max_f32 v[vgprValuC+11], s[sgpractivationAlpha], v[vgprValuC+11] // max(alpha, min(x, beta))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
label_Activation_End:
s_branch label_GW_End                              // jump to end
label_GW_End:

s_endpgm                                           // Kernel End
label_OptNLL_End:
label_GSU_3:

/******************************************/
/* Ord. NoLoadLoop - Begin                */
/******************************************/

/* iter 0 (last unrolled loop) */
/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */
/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */
/*  mfmaIndex:0  */
ds_read_b64 v[vgprValuA_X1_I0+0:vgprValuA_X1_I0+0+1], v[vgprLocalReadAddrA+0] offset:32 // L -> Reg lro=16 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X1_I0+0], v[vgprLocalReadAddrB+0] offset:1152 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X1_I0_D1+0], v[vgprLocalReadAddrB+0] offset:1216 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=1 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X1_I0+1], v[vgprLocalReadAddrB+0] offset:1280 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=2 oIdx=0 buffer=1 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X1_I0_D1+1], v[vgprLocalReadAddrB+0] offset:1344 // L -> Reg lro=512 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=3 oIdx=0 buffer=1 iui=0 sync LDS0
s_setprio 3                                        // store optimization
s_waitcnt lgkmcnt(5)                               // wait for prior local read local write old=0, new=5 newLW=0 newLR=5 for iteration == 0
/* pack scheduling: packAIdx:0, packBIdx:2 */
v_or_b32 v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0_D1+0] // pack two half Vgpr to one Vgpr
v_or_b32 v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0_D1+1] // pack two half Vgpr to one Vgpr
s_nop 1                                            // VALU packing writes to be consumed by matrix instruction
v_mfma_f32_16x16x16_f16 acc[0:3], v[vgprValuB_X0_I0+0+0+0:vgprValuB_X0_I0+0+0+0+1], v[vgprValuA_X0_I0+0+0+0:vgprValuA_X0_I0+0+0+0+1], acc[0:3] // left value = acc[0+0:3+0]
s_setprio 0                                        // store optimization
/* numPrefetchIter=0 */
/* dataAtIterA=-1 numReadsIterA=1 skipReadsIterA=1 readsPerIterA=1 */
/* dataAtIterB=-1 numReadsIterB=1 skipReadsIterB=1 readsPerIterB=4 */

/* iter 1 (last unrolled loop) */
/*  grEndMfmaIndex:0, lwStartMfmaIndex:0, lwEndMfmaIndex:0  */
/*  numMfmaForLR:0, syncPlrMfmaIndex:1  */
/*  mfmaIndex:1  */
s_waitcnt lgkmcnt(0)                               // wait for prior local read local write old=0, new=0 newLW=0 newLR=0
/* pack scheduling: packAIdx:0, packBIdx:2 */
v_or_b32 v[vgprValuB_X1_I0+0], v[vgprValuB_X1_I0+0], v[vgprValuB_X1_I0_D1+0] // pack two half Vgpr to one Vgpr
v_or_b32 v[vgprValuB_X1_I0+1], v[vgprValuB_X1_I0+1], v[vgprValuB_X1_I0_D1+1] // pack two half Vgpr to one Vgpr
s_nop 1                                            // VALU packing writes to be consumed by matrix instruction
v_mfma_f32_16x16x16_f16 acc[0:3], v[vgprValuB_X1_I0+0+0+0:vgprValuB_X1_I0+0+0+0+1], v[vgprValuA_X1_I0+0+0+0:vgprValuA_X1_I0+0+0+0+1], acc[0:3] // left value = acc[0+0:3+0]
/* numPrefetchIter=0 */
/* dataAtIterA=0 numReadsIterA=1 skipReadsIterA=0 readsPerIterA=1 */
/* dataAtIterB=0 numReadsIterB=1 skipReadsIterB=0 readsPerIterB=4 */
label_toPGR1end_OrdNLL:
label_PrefetchGlobalLastIterEnd:

/* Tail: add ValuA/B vgpr buffer [6...18) to pool */

/* Tail: add address/G2L vgpr [18...26) to pool */

/******************************************/
/* Tail Loop                              */
/******************************************/

/* local write reset offsets a */
v_and_b32 v[vgprLocalWriteAddrA], 0xf01fff, v[vgprLocalWriteAddrA] // reset to Red

/* local write reset offsets b */
v_and_b32 v[vgprLocalWriteAddrB], 0xf01fff, v[vgprLocalWriteAddrB] // reset to Red
/* Check out VGPR (numG2LA,numG2LB,numG2LMXSA,numG2LMXSB,numG2LMetadata) = (4,4,0,0,0) */
.set vgprG2LA_BASE, 6
.set vgprG2LA, vgprG2LA_BASE+0
.set vgprG2LB_BASE, 10
.set vgprG2LB, vgprG2LB_BASE+0

// numIterL = LOCAL_SPLITU * min(sizeL % LOCAL_DEPTHU, DEPTHU / LOCAL_SPLITU)
s_and_b32 s[sgprLoopCounterL], 31, s[sgprSizesSum+0] // s[sgprLoopCounterL] = s[sgprSizesSum+0] % 32
s_and_b32 s72, s[sgprGSU], 0x8000                  // SCC = (GSUC == 1) ?
s_cbranch_scc1 label_GSUC_TL                       // branch if GSUC == 1
s_cmp_lg_u32 s[sgprGSUSumIdx], s[sgprGSUSumIdx+1]  // gsuSumIdx == numIterPerWgRemainder
s_cmov_b32 s[sgprLoopCounterL], 0                  // numIter=0 if gsuSimIdx != numIterPerWgRemainder
s_branch label_GSUC_TL_End
label_GSUC_TL:
s_lshr_b32 s73, s[sgprSizesSum], 5                 // s73 = s[sgprSizesSum] / 32
s_and_b32 s74, s[sgprGSU], 0xfff                   // Restore GSU
v_cvt_f32_u32 v14, s74                             // s72 = s73 / s74
v_rcp_iflag_f32 v14, v14                           // s72 = s73 / s74
v_mov_b32 v15, 0x4f7ffffe                          // 2^32 - 512
v_mul_f32 v14, v15, v14                            // 2^32 / divisor
v_cvt_u32_f32 v14, v14                             // s72 = s73 / s74
v_mul_lo_u32 v15, v14, s74                         // refine 2^32 / divisor
v_sub_u32 v15, 0, v15                              // refine 2^32 / divisor
v_mul_hi_u32 v15, v14, v15                         // refine 2^32 / divisor
v_add_u32 v14, v14, v15                            // refine 2^32 / divisor
v_mul_hi_u32 v14, s73, v14                         // s72 = s73 / s74
v_mul_lo_u32 v15, v14, s74                         // s72 = s73 / s74
v_sub_u32 v15, s73, v15                            // s[sgprGSUSumIdx+1] = s73 % s74
v_cmpx_ge_u32 exec, v15, s74                       // remainder >= divisor?
v_add_u32 v14, 1, v14                              // quotient + 1
v_sub_u32 v15, v15, s74                            // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_cmpx_ge_u32 exec, v15, s74                       // remainder >= divisor?
v_add_u32 v14, 1, v14                              // quotient + 1
v_sub_u32 v15, v15, s74                            // remainder - divisor
s_mov_b64 exec, -1                                 // Reset exec
v_readfirstlane_b32 s72, v14                       // quotient
v_readfirstlane_b32 s[sgprGSUSumIdx+1], v15        // remainder
s_sub_u32 s73, s74, 1                              // GSU-1
s_cmp_eq_u32 s72, 0                                // quotient == 0
s_cselect_b32 s72, s[sgprGSUSumIdx+1], s73         // lastWg = (quotient==0) ? numIterPerWgRemainder : GSU-1
s_cmp_lg_u32 s[sgprGSUSumIdx], s72                 // gsuSumIdx == lastWg
s_cmov_b32 s[sgprLoopCounterL], 0                  // numIter=0 if gsuSumIdx != lastWg
label_GSUC_TL_End:
s_cmp_eq_u32 s[sgprLoopCounterL], 0                // numIterL == 0
s_mov_b32 s[sgprOrigLoopCounter], 0                // repurpose to count each localRead increment
s_cbranch_scc1 label_SkipTailLoopL                 // skip to end of tail loop b/c numIter==0

/* remove stagger offsets for tail loop */
//  removeStagger A
s_sub_i32 s72, 3, s[sgprStaggerUIter]
s_cmp_ge_i32 s72, 0
s_cbranch_scc0 label_Negative_2
s_mul_hi_u32 s73, s72, s[sgprGlobalReadIncsA+0]    // start offset S in bytes
s_mul_i32 s72, s72, s[sgprGlobalReadIncsA+0]       // start offset S in bytes
s_branch label_MultiplyDone_3
label_Negative_2:
s_abs_i32 s72, s72
s_mul_hi_u32 s73, s72, s[sgprGlobalReadIncsA+0]    // start offset S in bytes
s_mul_i32 s72, s72, s[sgprGlobalReadIncsA+0]       // start offset S in bytes
s_xor_b32 s72, s72, 0xffffffff
s_xor_b32 s73, s73, 0xffffffff
s_add_u32 s72, s72, 0x1
s_addc_u32 s73, s73, 0
label_MultiplyDone_3:
s_sub_u32 s72, s72, s[sgprWrapUA]                  // S - WrapU
s_subb_u32 s73, s73, s[sgprWrapUA+1]               // S - WrapU
s_add_u32 s[sgprSrdA+0], s[sgprSrdA+0], s72        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdA+1], s[sgprSrdA+1], s73       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitA+0], s[sgprShadowLimitA+0], s72 // limit -= inc)
s_subb_u32 s[sgprShadowLimitA+1], s[sgprShadowLimitA+1], s73 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitA+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdA+2], s[sgprShadowLimitA+0], BufferLimit // Move shadow to real if we are within 2^32
//  removeStagger B
s_sub_i32 s72, 3, s[sgprStaggerUIter]
s_cmp_ge_i32 s72, 0
s_cbranch_scc0 label_Negative_4
s_mul_hi_u32 s73, s72, s[sgprGlobalReadIncsB+0]    // start offset S in bytes
s_mul_i32 s72, s72, s[sgprGlobalReadIncsB+0]       // start offset S in bytes
s_branch label_MultiplyDone_5
label_Negative_4:
s_abs_i32 s72, s72
s_mul_hi_u32 s73, s72, s[sgprGlobalReadIncsB+0]    // start offset S in bytes
s_mul_i32 s72, s72, s[sgprGlobalReadIncsB+0]       // start offset S in bytes
s_xor_b32 s72, s72, 0xffffffff
s_xor_b32 s73, s73, 0xffffffff
s_add_u32 s72, s72, 0x1
s_addc_u32 s73, s73, 0
label_MultiplyDone_5:
s_sub_u32 s72, s72, s[sgprWrapUB]                  // S - WrapU
s_subb_u32 s73, s73, s[sgprWrapUB+1]               // S - WrapU
s_add_u32 s[sgprSrdB+0], s[sgprSrdB+0], s72        // gra SRD += inc(lower)
s_addc_u32 s[sgprSrdB+1], s[sgprSrdB+1], s73       // gra SRD += inc(upper)
s_sub_u32 s[sgprShadowLimitB+0], s[sgprShadowLimitB+0], s72 // limit -= inc)
s_subb_u32 s[sgprShadowLimitB+1], s[sgprShadowLimitB+1], s73 // limit -= inc)
s_cmp_eq_u32 s[sgprShadowLimitB+1], 0              // are we within 2^32?
s_cselect_b32 s[sgprSrdB+2], s[sgprShadowLimitB+0], BufferLimit // Move shadow to real if we are within 2^32

/* Update M0 for DTLDS */

/* Tail global read A */
buffer_load_short_d16 v[vgprG2LA+0+0], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], 0 offen offset:0 // load one buffer value
buffer_load_short_d16_hi v[vgprG2LA+0+2], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+0] offen offset:0 // load one buffer value
buffer_load_short_d16 v[vgprG2LA+1+0], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+1] offen offset:0 // load one buffer value
buffer_load_short_d16_hi v[vgprG2LA+1+2], v[vgprGlobalReadOffsetA+0], s[sgprSrdA:sgprSrdA+3], s[sgprScalarGlobalReadOffsetA+2] offen offset:0 // load one buffer value

/* Update M0 for DTLDS */

/* Tail global read B */
buffer_load_short_d16 v[vgprG2LB+0+0], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], 0 offen offset:0 // load one buffer value
buffer_load_short_d16_hi v[vgprG2LB+0+2], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+0] offen offset:0 // load one buffer value
buffer_load_short_d16 v[vgprG2LB+1+0], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+1] offen offset:0 // load one buffer value
buffer_load_short_d16_hi v[vgprG2LB+1+2], v[vgprGlobalReadOffsetB+0], s[sgprSrdB:sgprSrdB+3], s[sgprScalarGlobalReadOffsetB+2] offen offset:0 // load one buffer value
s_waitcnt vmcnt(0)                                 // 2wait for global read
// Skip force waitcnt0
s_barrier

/* local write a */
ds_write_b16 v[vgprLocalWriteAddrA+0], v[vgprG2LA+0] offset:0 // lwoA_0_0_0_0 = (0*LSCA)*(MT0I+PAD) + (0*LSPA) = 0 sync LDS0
ds_write_b16_d16_hi v[vgprLocalWriteAddrA+0], v[vgprG2LA+2] offset:544 // lwoA_0_0_1_0 = (0*LSCA)*(MT0I+PAD) + (1*LSPA) = 544 sync LDS0
ds_write_b16 v[vgprLocalWriteAddrA+0], v[vgprG2LA+1] offset:1088 // lwoA_0_0_2_0 = (0*LSCA)*(MT0I+PAD) + (2*LSPA) = 1088 sync LDS0
ds_write_b16_d16_hi v[vgprLocalWriteAddrA+0], v[vgprG2LA+3] offset:1632 // lwoA_0_0_3_0 = (0*LSCA)*(MT0I+PAD) + (3*LSPA) = 1632 sync LDS0

/* local write b */
ds_write_b16 v[vgprLocalWriteAddrB+0], v[vgprG2LB+0] offset:0 // lwoB_0_0_0_0 = (0*LSCB) + (0*LSPB)(*MT1J+PAD) = 0 sync LDS0
ds_write_b16_d16_hi v[vgprLocalWriteAddrB+0], v[vgprG2LB+2] offset:576 // lwoB_0_0_1_0 = (0*LSCB) + (1*LSPB)(*MT1J+PAD) = 576 sync LDS0
ds_write_b16 v[vgprLocalWriteAddrB+0], v[vgprG2LB+1] offset:1152 // lwoB_0_0_2_0 = (0*LSCB) + (2*LSPB)(*MT1J+PAD) = 1152 sync LDS0
ds_write_b16_d16_hi v[vgprLocalWriteAddrB+0], v[vgprG2LB+3] offset:1728 // lwoB_0_0_3_0 = (0*LSCB) + (3*LSPB)(*MT1J+PAD) = 1728 sync LDS0

/* Recalc local read offsets */
s_waitcnt lgkmcnt(0)                               // 5wait for local write
// Skip force waitcnt0
s_barrier                                          // Tail loop LW->LR, sync LDS0
.set vgprG2LA_BASE, UNDEF
.set vgprG2LA, UNDEF
.set vgprG2LB_BASE, UNDEF
.set vgprG2LB, UNDEF
.set vgprValuA_X0_I0_BASE, 6
.set vgprValuA_X0_I0, vgprValuA_X0_I0_BASE+0
.set vgprValuA_X1_I0, vgprValuA_X0_I0_BASE+2
.set vgprValuB_X0_I0_BASE, 10
.set vgprValuB_X0_I0, vgprValuB_X0_I0_BASE+0
.set vgprValuB_X1_I0, vgprValuB_X0_I0_BASE+2
.set vgprValuB_X0_I0_D0_PACK, 14
.set vgprValuB_X0_I0_D1, vgprValuB_X0_I0_D0_PACK+0
.set vgprValuB_X1_I0_D1, vgprValuB_X0_I0_D0_PACK+2

/* Tail: local read reset offsets a */

/* localReadResetOffsets */
/* handled internally */
v_and_b32 v[vgprLocalReadAddrA+0], 0x1fff, v[vgprLocalReadAddrA+0] // reset Red,Blk -> Red

/* Tail: local read reset offsets b */

/* localReadResetOffsets */
/* handled internally */
v_and_b32 v[vgprLocalReadAddrB+0], 0x1fff, v[vgprLocalReadAddrB+0] // reset Red,Blk -> Red

/* Tail: local read init pointers a */

/* localReadInitPointers */

/* Tail: local read init pointers b */

/* localReadInitPointers */

/* tail loop: macs */
.align 16
label_TailLoopBeginL:

/* local read a */
ds_read_b64 v[vgprValuA_X0_I0+0:vgprValuA_X0_I0+0+1], v[vgprLocalReadAddrA+0] offset:0 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=0 iui=0 sync LDS0

/* local read b */
ds_read_u16 v[vgprValuB_X0_I0+0], v[vgprLocalReadAddrB+0] offset:0 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=0 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X0_I0_D1+0], v[vgprLocalReadAddrB+0] offset:64 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=1 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16 v[vgprValuB_X0_I0+1], v[vgprLocalReadAddrB+0] offset:128 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=2 oIdx=0 buffer=0 iui=0 sync LDS0
ds_read_u16_d16_hi v[vgprValuB_X0_I0_D1+1], v[vgprLocalReadAddrB+0] offset:192 // L -> Reg lro=0 swapByteOffset=0 ti=32 vIdx=0 eIdx=0 rIdx=3 oIdx=0 buffer=0 iui=0 sync LDS0

/* local read inc a */
s_mov_b32 s8, 32                                   // inc
v_add_co_u32 v[vgprLocalReadAddrA+0], vcc, s8, v[vgprLocalReadAddrA+0] // lrA += 32 (bpeDS)

/* local read inc b */
/* Adding additional 128 pad since cumulative inc has reached 256 */
s_mov_b32 s8, 1152                                 // inc
v_add_co_u32 v[vgprLocalReadAddrB+0], vcc, s8, v[vgprLocalReadAddrB+0] // lrB += 1024 ((MT+PAD)*bpeDS)
s_waitcnt lgkmcnt(0)                               // 4wait for local read
v_or_b32 v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0+0], v[vgprValuB_X0_I0_D1+0] // pack two half Vgpr to one Vgpr
v_or_b32 v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0+1], v[vgprValuB_X0_I0_D1+1] // pack two half Vgpr to one Vgpr
v_and_b32 v18, 63, v[vgprSerial]                   // v18 = v[vgprSerial] % 64
v_lshrrev_b32 v18, 4, v18                          // 18 = 18 / 16
v_lshlrev_b32 v18, 2, v18                          // v18 = v18 * 4
v_cmp_ge_i32 s[72:73], v18, s[sgprLoopCounterL]    // check K index >= Size L
v_cndmask_b32 v[vgprValuA_X0_I0+0+0+0+0], v[vgprValuA_X0_I0+0+0+0+0], 0, s[72:73] // set 0 if K_idx >= sizeL
v_cndmask_b32 v[vgprValuA_X0_I0+0+0+0+1], v[vgprValuA_X0_I0+0+0+0+1], 0, s[72:73] // set 0 if K_idx >= sizeL
v_cndmask_b32 v[vgprValuB_X0_I0+0+0+0+0], v[vgprValuB_X0_I0+0+0+0+0], 0, s[72:73] // set 0 if K_idx >= sizeL
v_cndmask_b32 v[vgprValuB_X0_I0+0+0+0+1], v[vgprValuB_X0_I0+0+0+0+1], 0, s[72:73] // set 0 if K_idx >= sizeL
v_sub_u32 v19, s[sgprLoopCounterL], v18            // get distance between size and k index
v_cmp_lt_i32 s[72:73], v19, 4                      // set partial 0 if distance less than input per thread
s_and_b32 s74, s[sgprSizeL], 7                     // if summation is multiple of 8, skip masking
s_cmp_eq_u32 s74, 0
s_cbranch_scc1 label_TailLoop_SkipZeroOutMask_6    // skip mask
s_and_b32 s74, s[sgprLoopCounterL], 3              // get inputs for edge thread
s_sub_u32 s74, 4, s74                              // use shift to fill 0 for outside element
s_lshl_b32 s74, s74, 4                             // use shift to fill 0 for outside element
v_lshlrev_b64 v[20:21], s74, v[vgprValuA_X0_I0+0+0+0+0:vgprValuA_X0_I0+0+0+0+0+1]
v_cndmask_b32 v[vgprValuA_X0_I0+0+0+0+0], v[vgprValuA_X0_I0+0+0+0+0], v20, s[72:73]
v_cndmask_b32 v[vgprValuA_X0_I0+0+0+0+1], v[vgprValuA_X0_I0+0+0+0+1], v21, s[72:73]
v_lshlrev_b64 v[20:21], s74, v[vgprValuB_X0_I0+0+0+0+0:vgprValuB_X0_I0+0+0+0+0+1]
v_cndmask_b32 v[vgprValuB_X0_I0+0+0+0+0], v[vgprValuB_X0_I0+0+0+0+0], v20, s[72:73]
v_cndmask_b32 v[vgprValuB_X0_I0+0+0+0+1], v[vgprValuB_X0_I0+0+0+0+1], v21, s[72:73]
label_TailLoop_SkipZeroOutMask_6:
s_nop 1
v_mfma_f32_16x16x16_f16 acc[0:3], v[vgprValuB_X0_I0+0+0+0:vgprValuB_X0_I0+0+0+0+1], v[vgprValuA_X0_I0+0+0+0:vgprValuA_X0_I0+0+0+0+1], acc[0:3] // left value = acc[0+0:3+0]

/* closeLoop loopL finalLoop=1 tailLoop=1 */
s_sub_i32 s[sgprLoopCounterL], s[sgprLoopCounterL], 0x10 // dec counterL (tailLoop)
s_add_u32 s[sgprOrigLoopCounter], s[sgprOrigLoopCounter], 0x10 // inc counterL
s_cmp_le_i32 s[sgprLoopCounterL], 0x0              // counterL<=0
s_cbranch_scc0 label_TailLoopBeginL                // restart LoopL
label_TailLoopEndL:
label_SkipTailLoopL:
.set vgprValuA_X0_I0_BASE, UNDEF
.set vgprValuA_X0_I0, UNDEF
.set vgprValuA_X1_I0, UNDEF
.set vgprValuB_X0_I0_BASE, UNDEF
.set vgprValuB_X0_I0, UNDEF
.set vgprValuB_X1_I0, UNDEF
.set vgprValuB_X0_I0_D0_PACK, UNDEF
.set vgprValuB_X0_I0_D1, UNDEF
.set vgprValuB_X1_I0_D1, UNDEF

/* Tail: add MISC Vgpr [0...6) to pool */
label_Summation_End_7:
s_setprio 0                                        // optimization store
.set sgprWGM, UNDEF
.set sgprLoopCounterL, UNDEF
.set sgprOrigLoopCounter, UNDEF
.set sgprAddressA, UNDEF
.set sgprAddressB, UNDEF
.set sgprStridesA, UNDEF
.set sgprStridesB, UNDEF
.set sgprStaggerUIter, UNDEF
.set sgprSrdA, UNDEF
.set sgprSrdB, UNDEF
.set sgprShadowLimitA, UNDEF
.set sgprShadowLimitB, UNDEF
.set sgprWrapUA, UNDEF
.set sgprWrapUB, UNDEF
.set sgprGlobalReadIncsA, UNDEF
.set sgprGlobalReadIncsB, UNDEF
.set sgprScalarGlobalReadOffsetA, UNDEF
.set sgprScalarGlobalReadOffsetB, UNDEF
/* load store sgprs */
.set sgprAddressScaleAlphaVec, 48
.set sgprAddressBias, 50
.set sgprBiasType, 52
.set sgprBiasStride, 53
.set sgpractivationAlpha, 54
.set sgpractivationBeta, 55
.set sgprActivationType, 56
s_and_b32 s8, s[sgprGSU], 0xfff                    // Restore GSU
s_cmp_eq_u32 s8, 1                                 // GSU == 1 ?
s_cbranch_scc0 label_GSU_4                         // branch if GSU != 1
/* Check if custom structure pointer is null */
s_and_b32 s8, s[sgprArgType], 0xff                 // mask ArgType domain (bits 8+ are internal flags)
s_cmp_eq_u32 s8, 2                                 // ArgType == 2 ?
s_cbranch_scc1 label_LoadExternalEpilogueStruct_1  // branch if ArgType == 2
s_load_dwordx8 s[48:55], s[sgprKernArgAddress:sgprKernArgAddress+1], 88 // 88
s_load_dword s56, s[sgprKernArgAddress:sgprKernArgAddress+1], 120 // 120
s_branch label_LoadExternalEpilogueStructEnd_1
label_LoadExternalEpilogueStruct_1:
s_load_dwordx4 s[48:51], s[sgprKernArgAddress:sgprKernArgAddress+1], 144 // 144
s_load_dwordx2 s[52:53], s[sgprKernArgAddress:sgprKernArgAddress+1], 160 // 160
s_load_dwordx2 s[54:55], s[sgprKernArgAddress:sgprKernArgAddress+1], 184 // 184
s_load_dword s56, s[sgprKernArgAddress:sgprKernArgAddress+1], 192 // 192
label_LoadExternalEpilogueStructEnd_1:
label_GSU_4:
.set sgprSrdScaleAlphaVec, 28
.set sgprSrdBias, 32

/* Mapping of Acc register -> C Vgpr register */

/* not-LocalSplitU: global write indices */
/* computeStoreVgprs */
v_lshrrev_b32 v4, 6, v[vgprSerial]                 // 4 = Serial / 64
v_lshrrev_b32 v5, 1, v4                            // 5 = 4 / 2
v_mul_lo_u32 v5, 0x10, v5                          // wave coordination offset 1
v_and_b32 v1, 63, v[vgprSerial]                    // v1 = v[vgprSerial] % 64
v_lshrrev_b32 v1, 4, v1                            // 1 = 1 / 16
v_lshlrev_b32 v1, 2, v1                            // thread0 * continuous_output
v_add_lshl_u32 v1, v5, v1, 0                       // coordination 1 = vwB *(wave_id1 + tid1)
v_mul_lo_u32 v2, v1, s[sgprStrideC1J]              //  offset 1
v_mul_lo_u32 v3, v1, s[sgprStrideD1J]              //  offset 1
v_and_b32 v0, 1, v4                                // v0 = v4 % 2
v_mul_lo_u32 v0, 0x10, v0                          // wave coordination offset 0
v_and_b32 v5, 15, v[vgprSerial]                    // v5 = v[vgprSerial] % 16
v_add_lshl_u32 v0, v5, v0, 0                       // coordination 0 = vwA * (wave_id0 + tid0)
s_mul_i32 s8, 32, s[sgprWorkGroup0]                // wgp0 * MT0
v_add_u32 v0, s8, v0                               // coord 0 = (tid0/MI_m)*4 + waveG0*MIB_m + MT0*SG0
s_mul_i32 s8, 32, s[sgprWorkGroup1]                // wgp1 * MT1
v_add_u32 v1, s8, v1                               // coord 1 = (tid0%MI_m) + waveG1*MIB_n + MT1*SG1

/* not-LocalSplitU: global write */

/******************************************/
/* Global Write Elements                  */
/******************************************/
s_waitcnt lgkmcnt(0)                               // wait for 36 bytes of kern args.
s_and_b32 s8, s[sgprGSU], 0xfff                    // Restore GSU
s_cmp_eq_u32 s8, 1                                 // GSU == 1 ?
s_cbranch_scc1 label_GSU_5                         // branch if GSU == 1
.set sgprAddressScaleAlphaVec, UNDEF
.set sgprSrdScaleAlphaVec, UNDEF
label_GW_B0_MB:
label_GW_B0_FD0_MB:

/* Edge/NonEdge store path check (M): Size % 32 > 0 -> Edge store; else -> NonEdge store */
s_and_b32 s28, 31, s[sgprSizeI]                    // s28 = s[sgprSizeI] % 32
s_add_u32 s29, -0x1, s[sgprNumWorkGroups0]
s_cmp_ge_u32 s[sgprWorkGroup0], s29                // wg0 >= nwg0-1 ?
s_cselect_b32 s28, s28, 0                          // set rem
s_cmpk_gt_u32 s28, 0                               // rem > 0
s_cbranch_scc1 label_GW_B0_FD0_VW1_MB_Else         // jump if edges required

/* Edge/NonEdge store path check (N (isSize1)): Size % 32 > 0 -> Edge store; else -> NonEdge store */
s_and_b32 s28, 31, s[sgprSizeJ]                    // s28 = s[sgprSizeJ] % 32
s_add_u32 s29, -0x1, s[sgprNumWorkGroups1]
s_cmp_ge_u32 s[sgprWorkGroup1], s29                // wg1 >= nwg1-1
s_cselect_b32 s28, s28, 0                          // set rem
s_cmpk_gt_u32 s28, 0                               // rem > 0
s_cbranch_scc1 label_GW_B0_FD0_VW1_MB_Then         // jump if edges required
label_GW_B0_FD0_VW1_MB_NonEdge:

/* edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=2 */
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+9], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+10], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */

/* apply mask, calc new C and issue writes */
buffer_store_dword v9, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+9], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+10], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */

/* apply mask, calc new C and issue writes */
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v9, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_GW_End_1                            // jump to end
label_GW_B0_FD0_VW1_MB_NonEdgeEnd:
label_GW_B0_FD0_VW1_MB_Else:
label_GW_B0_FD0_VW1_MB_Then:

/* edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2 perElementMaskS=0 elementsPerBatch=2 */
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v9, v3, v0, 2                       // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v9, v6, v9, s[62:63]                 // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v10, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v10, v6, v10, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */

/* apply mask, calc new C and issue writes */
buffer_store_dword v7, v9, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
buffer_store_dword v8, v10, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v9, v3, v0, 2                       // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v9, v6, v9, s[62:63]                 // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v10, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v10, v6, v10, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */

/* apply mask, calc new C and issue writes */
buffer_store_dword v7, v9, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
buffer_store_dword v8, v10, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_GW_End_1                            // jump to end
label_GW_End_1:
s_getpc_b64 s[28:29]                               // addr of next instr
s_add_i32 s30, label_KernelEnd, 4                  // target branch offset
s_add_u32 s28, s28, s30                            // add target branch offset
s_addc_u32 s29, s29, 0                             // add high and carry
s_setpc_b64 s[28:29]                               // branch to label_KernelEnd
label_GSU_5:
.set sgprAddressScaleAlphaVec, 48
.set sgprSrdScaleAlphaVec, 28
s_mov_b64 s[sgprSrdScaleAlphaVec+0:sgprSrdScaleAlphaVec+0+1], s[sgprAddressScaleAlphaVec+0:sgprAddressScaleAlphaVec+0+1] // init SRD base address
s_mov_b32 s[sgprSrdScaleAlphaVec+3], Srd127_96     // Set bits 127_96 in post-loop SRD
s_cmp_eq_u64 s[sgprAddressScaleAlphaVec+0:sgprAddressScaleAlphaVec+0+1], 0 // AddressScaleAlphaVec == 0 (null) ?
s_cselect_b32 s[sgprSrdScaleAlphaVec+2], 0, s[sgprSizeI] // num_records = (Address == 0) ? 0 : len

s_mul_i32 s[sgprSrdScaleAlphaVec+2], 0x4, s[sgprSrdScaleAlphaVec+2] // ScaleAlphaVec scaled by BPE
s_add_u32 s8, s[sgprWorkGroup2], 0x1
s_mul_i32 s8, s[sgprBiasStride], s8                // stride * (wg+1)
s_cmp_eq_u32 s8, 0                                 // bias stride = 0?
s_cselect_b32 s8, s[sgprSizeI], s8
s_mov_b64 s[sgprSrdBias+0:sgprSrdBias+0+1], s[sgprAddressBias+0:sgprAddressBias+0+1] // init SRD base address
s_mov_b32 s[sgprSrdBias+3], Srd127_96              // Set bits 127_96 in post-loop SRD
s_cmp_eq_u64 s[sgprAddressBias+0:sgprAddressBias+0+1], 0 // AddressBias == 0 (null) ?
s_cselect_b32 s[sgprSrdBias+2], 0, s8              // num_records = (Address == 0) ? 0 : len

label_Load_Biasf32_0_1:
s_cmpk_lg_u32 s[sgprBiasType], 0                   // BiasType != 0
s_cbranch_scc1 label_Load_Biasf16_0_1              // Branch if true

/******************************************/
/* Read vector to LDS                     */
/******************************************/
s_mul_i32 s8, 32, s[sgprWorkGroup0]                // wgp0 * MT0
v_add_u32 v8, s8, v[vgprSerial]                    // coord 0 = wgp0 * MT0 + thread offset
s_mul_i32 s[sgprSrdBias+2], 0x4, s[sgprSrdBias+2]  // scaled by BPE
s_mul_i32 s8, s[sgprBiasStride], s[sgprWorkGroup2] // Stride * WG
v_add_u32 v6, s8, v8                               // coord 0 = wgp0 * MT0 + thread offset + Stride * WG
v_lshlrev_b32 v6, 0x2, v6                          // Global bias address scaled by BPE
v_lshlrev_b32 v7, 0x2, v8                          // Global scaleAlpha address scaled by BPE
s_mul_i32 s8, 32, s[sgprWorkGroup1]                // wgp1 * MT1
v_add_u32 v8, s8, v[vgprSerial]                    // coord 1 = wgp1 * MT1 + thread offset
buffer_load_dword v4, v6, s[sgprSrdBias:sgprSrdBias+3], 0 offen offset:0 // Load Bias
buffer_load_dword v5, v7, s[sgprSrdScaleAlphaVec:sgprSrdScaleAlphaVec+3], 0 offen offset:0 // Load ScaleAlphaVec
v_lshlrev_b32 v8, 0x2, v[vgprSerial]               // Local address scaled by BPE
s_barrier                                          // wait for all global loads.
s_waitcnt vmcnt(1)                                 // wait for global load
ds_write_b32 v8, v4 offset:0                       // store bias
v_cmp_gt_u32 s[sgprAddressScaleAlphaVec:sgprAddressScaleAlphaVec+1], s[sgprSrdScaleAlphaVec+2], 0 //  == 0 ?
s_waitcnt vmcnt(0)                                 // wait for global load
v_cndmask_b32 v5, 1.0, v5, s[sgprAddressScaleAlphaVec:sgprAddressScaleAlphaVec+1] // 1. mul 1 if 0
ds_write_b32 v8, v5 offset:1024                    // store scaleAlpha
s_branch label_Load_Bias_End_1                     // Branch to load bias end
label_Load_Biasf16_0_1:
s_cmpk_lg_u32 s[sgprBiasType], 4                   // BiasType != 4
s_cbranch_scc1 label_Load_Bias_End_1               // Branch if true

/******************************************/
/* Read vector to LDS                     */
/******************************************/
s_mul_i32 s8, 32, s[sgprWorkGroup0]                // wgp0 * MT0
v_add_u32 v8, s8, v[vgprSerial]                    // coord 0 = wgp0 * MT0 + thread offset
s_mul_i32 s[sgprSrdBias+2], 0x2, s[sgprSrdBias+2]  // scaled by BPE
s_mul_i32 s8, s[sgprBiasStride], s[sgprWorkGroup2] // Stride * WG
v_add_u32 v6, s8, v8                               // coord 0 = wgp0 * MT0 + thread offset + Stride * WG
v_lshlrev_b32 v6, 0x1, v6                          // Global bias address scaled by BPE
v_lshlrev_b32 v7, 0x2, v8                          // Global scaleAlpha address scaled by BPE
s_mul_i32 s8, 32, s[sgprWorkGroup1]                // wgp1 * MT1
v_add_u32 v8, s8, v[vgprSerial]                    // coord 1 = wgp1 * MT1 + thread offset
buffer_load_short_d16 v4, v6, s[sgprSrdBias:sgprSrdBias+3], 0 offen offset:0 // Load Bias
buffer_load_dword v5, v7, s[sgprSrdScaleAlphaVec:sgprSrdScaleAlphaVec+3], 0 offen offset:0 // Load ScaleAlphaVec
v_lshlrev_b32 v8, 0x2, v[vgprSerial]               // Local address scaled by BPE
s_barrier                                          // wait for all global loads.
s_waitcnt vmcnt(1)                                 // wait for global load
v_cvt_f32_f16 v4, v4 src0_sel:WORD_0               // convert to FP32
ds_write_b32 v8, v4 offset:0                       // store bias
v_cmp_gt_u32 s[sgprAddressScaleAlphaVec:sgprAddressScaleAlphaVec+1], s[sgprSrdScaleAlphaVec+2], 0 //  == 0 ?
s_waitcnt vmcnt(0)                                 // wait for global load
v_cndmask_b32 v5, 1.0, v5, s[sgprAddressScaleAlphaVec:sgprAddressScaleAlphaVec+1] // 1. mul 1 if 0
ds_write_b32 v8, v5 offset:1024                    // store scaleAlpha
s_branch label_Load_Bias_End_1                     // Branch to load bias end
label_Load_Bias_End_1:
.set sgprAddressScaleAlphaVec, UNDEF
.set sgprSrdScaleAlphaVec, UNDEF
s_cmpk_eq_u32 s[sgprBeta], 0                       // Beta == 0
s_cbranch_scc0 label_GW_B1_GSU1                    // Branch if Beta is not zero

label_GW_B0_GSU1:
label_GW_B0_FD0_GSU1:

/* Edge/NonEdge store path check (M): Size % 32 > 0 -> Edge store; else -> NonEdge store */
s_and_b32 s28, 31, s[sgprSizeI]                    // s28 = s[sgprSizeI] % 32
s_add_u32 s29, -0x1, s[sgprNumWorkGroups0]
s_cmp_ge_u32 s[sgprWorkGroup0], s29                // wg0 >= nwg0-1 ?
s_cselect_b32 s28, s28, 0                          // set rem
s_cmpk_gt_u32 s28, 0                               // rem > 0
s_cbranch_scc1 label_GW_B0_FD0_VW1_GSU1_Else       // jump if edges required

/* Edge/NonEdge store path check (N (isSize1)): Size % 32 > 0 -> Edge store; else -> NonEdge store */
s_and_b32 s28, 31, s[sgprSizeJ]                    // s28 = s[sgprSizeJ] % 32
s_add_u32 s29, -0x1, s[sgprNumWorkGroups1]
s_cmp_ge_u32 s[sgprWorkGroup1], s29                // wg1 >= nwg1-1
s_cselect_b32 s28, s28, 0                          // set rem
s_cmpk_gt_u32 s28, 0                               // rem > 0
s_cbranch_scc1 label_GW_B0_FD0_VW1_GSU1_Then       // jump if edges required
label_GW_B0_FD0_VW1_GSU1_NonEdge:

/* edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=2 */
s_cmpk_eq_u32 s[sgprActivationType], 0             // activationType == 0
s_cbranch_scc1 label_Activation_None_4             // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 3             // activationType == 3
s_cbranch_scc1 label_Activation_Gelu_4             // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 5             // activationType == 5
s_cbranch_scc1 label_Activation_Relu_4             // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 6             // activationType == 6
s_cbranch_scc1 label_Activation_Sigmoid_4          // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 11            // activationType == 11
s_cbranch_scc1 label_Activation_Silu_4             // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 13            // activationType == 13
s_cbranch_scc1 label_Activation_Clamp_4            // Branch if true
label_Activation_None_4:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_4
label_Activation_Gelu_4:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+10]          // k1 * x
v_fma_f32 v4, v[vgprValuC+10], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+10], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+11]          // k1 * x
v_fma_f32 v4, v[vgprValuC+11], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+11], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+10]          // k1 * x
v_fma_f32 v4, v[vgprValuC+10], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+10], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+11]          // k1 * x
v_fma_f32 v4, v[vgprValuC+11], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+11], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_4
label_Activation_Relu_4:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_max_f32 v[vgprValuC+10], v[vgprValuC+10], 0      // x = max(0, x)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_max_f32 v[vgprValuC+11], v[vgprValuC+11], 0      // x = max(0, x)
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_max_f32 v[vgprValuC+10], v[vgprValuC+10], 0      // x = max(0, x)
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_max_f32 v[vgprValuC+11], v[vgprValuC+11], 0      // x = max(0, x)
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_4
label_Activation_Sigmoid_4:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v[vgprValuC+10], 0xbfb8aa3b, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+10], v[vgprValuC+10]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+10], 1.0, v[vgprValuC+10]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+10], v[vgprValuC+10]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v[vgprValuC+11], 0xbfb8aa3b, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+11], v[vgprValuC+11]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+11], 1.0, v[vgprValuC+11]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+11], v[vgprValuC+11]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v[vgprValuC+10], 0xbfb8aa3b, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+10], v[vgprValuC+10]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+10], 1.0, v[vgprValuC+10]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+10], v[vgprValuC+10]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v[vgprValuC+11], 0xbfb8aa3b, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+11], v[vgprValuC+11]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+11], 1.0, v[vgprValuC+11]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+11], v[vgprValuC+11]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_4
label_Activation_Silu_4:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+10], v[vgprValuC+10], v4     // x / (1 + exp(-x))
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+11], v[vgprValuC+11], v4     // x / (1 + exp(-x))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+10], v[vgprValuC+10], v4     // x / (1 + exp(-x))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+11], v[vgprValuC+11], v4     // x / (1 + exp(-x))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_4
label_Activation_Clamp_4:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_min_f32 v[vgprValuC+10], s[sgpractivationBeta], v[vgprValuC+10] // min(x, beta)
v_max_f32 v[vgprValuC+10], s[sgpractivationAlpha], v[vgprValuC+10] // max(alpha, min(x, beta))
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_min_f32 v[vgprValuC+11], s[sgpractivationBeta], v[vgprValuC+11] // min(x, beta)
v_max_f32 v[vgprValuC+11], s[sgpractivationAlpha], v[vgprValuC+11] // max(alpha, min(x, beta))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
ds_read_b32 v12, v9 offset:0                       // load Bias
ds_read_b32 v13, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0)                               // dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+10], v12, v[vgprValuC+10]    // C += bias
v_min_f32 v[vgprValuC+10], s[sgpractivationBeta], v[vgprValuC+10] // min(x, beta)
v_max_f32 v[vgprValuC+10], s[sgpractivationAlpha], v[vgprValuC+10] // max(alpha, min(x, beta))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+11], v12, v[vgprValuC+11]    // C += bias
v_min_f32 v[vgprValuC+11], s[sgpractivationBeta], v[vgprValuC+11] // min(x, beta)
v_max_f32 v[vgprValuC+11], s[sgpractivationAlpha], v[vgprValuC+11] // max(alpha, min(x, beta))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
label_Activation_End_4:
s_branch label_GW_End_2                            // jump to end
label_GW_B0_FD0_VW1_GSU1_NonEdgeEnd:
label_GW_B0_FD0_VW1_GSU1_Else:
label_GW_B0_FD0_VW1_GSU1_Then:

/* edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2 perElementMaskS=0 elementsPerBatch=2 */
s_cmpk_eq_u32 s[sgprActivationType], 0             // activationType == 0
s_cbranch_scc1 label_Activation_None_3             // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 3             // activationType == 3
s_cbranch_scc1 label_Activation_Gelu_3             // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 5             // activationType == 5
s_cbranch_scc1 label_Activation_Relu_3             // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 6             // activationType == 6
s_cbranch_scc1 label_Activation_Sigmoid_3          // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 11            // activationType == 11
s_cbranch_scc1 label_Activation_Silu_3             // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 13            // activationType == 13
s_cbranch_scc1 label_Activation_Clamp_3            // Branch if true
label_Activation_None_3:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_3
label_Activation_Gelu_3:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+7]           // k1 * x
v_fma_f32 v4, v[vgprValuC+7], v4, 1.0              // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+7], v4                   // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+7], v4                   // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+7], 0.5, v4                  // 0.5 * x * (1 + tanh(...))
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+8]           // k1 * x
v_fma_f32 v4, v[vgprValuC+8], v4, 1.0              // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+8], v4                   // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+8], v4                   // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+8], 0.5, v4                  // 0.5 * x * (1 + tanh(...))
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+7]           // k1 * x
v_fma_f32 v4, v[vgprValuC+7], v4, 1.0              // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+7], v4                   // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+7], v4                   // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+7], 0.5, v4                  // 0.5 * x * (1 + tanh(...))
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+8]           // k1 * x
v_fma_f32 v4, v[vgprValuC+8], v4, 1.0              // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+8], v4                   // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+8], v4                   // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+8], 0.5, v4                  // 0.5 * x * (1 + tanh(...))
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_3
label_Activation_Relu_3:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_max_f32 v[vgprValuC+7], v[vgprValuC+7], 0        // x = max(0, x)
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_max_f32 v[vgprValuC+8], v[vgprValuC+8], 0        // x = max(0, x)
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_max_f32 v[vgprValuC+7], v[vgprValuC+7], 0        // x = max(0, x)
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_max_f32 v[vgprValuC+8], v[vgprValuC+8], 0        // x = max(0, x)
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_3
label_Activation_Sigmoid_3:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_mul_f32 v[vgprValuC+7], 0xbfb8aa3b, v[vgprValuC+7] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+7], v[vgprValuC+7]           // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+7], 1.0, v[vgprValuC+7]      // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+7], v[vgprValuC+7]           // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_mul_f32 v[vgprValuC+8], 0xbfb8aa3b, v[vgprValuC+8] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+8], v[vgprValuC+8]           // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+8], 1.0, v[vgprValuC+8]      // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+8], v[vgprValuC+8]           // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_mul_f32 v[vgprValuC+7], 0xbfb8aa3b, v[vgprValuC+7] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+7], v[vgprValuC+7]           // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+7], 1.0, v[vgprValuC+7]      // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+7], v[vgprValuC+7]           // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_mul_f32 v[vgprValuC+8], 0xbfb8aa3b, v[vgprValuC+8] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+8], v[vgprValuC+8]           // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+8], 1.0, v[vgprValuC+8]      // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+8], v[vgprValuC+8]           // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_3
label_Activation_Silu_3:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+7]  //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+7], v[vgprValuC+7], v4       // x / (1 + exp(-x))
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+8]  //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+8], v[vgprValuC+8], v4       // x / (1 + exp(-x))
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+7]  //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+7], v[vgprValuC+7], v4       // x / (1 + exp(-x))
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+8]  //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+8], v[vgprValuC+8], v4       // x / (1 + exp(-x))
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_3
label_Activation_Clamp_3:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_min_f32 v[vgprValuC+7], s[sgpractivationBeta], v[vgprValuC+7] // min(x, beta)
v_max_f32 v[vgprValuC+7], s[sgpractivationAlpha], v[vgprValuC+7] // max(alpha, min(x, beta))
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_min_f32 v[vgprValuC+8], s[sgpractivationBeta], v[vgprValuC+8] // min(x, beta)
v_max_f32 v[vgprValuC+8], s[sgpractivationAlpha], v[vgprValuC+8] // max(alpha, min(x, beta))
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v12, v0, s58
v_lshlrev_b32 v12, 0x2, v12                        // Bias address scaled by BPE
ds_read_b32 v9, v12 offset:0                       // load Bias
ds_read_b32 v10, v12 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v11, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v11, v6, v11, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v14, v0, s58
v_lshlrev_b32 v14, 0x2, v14                        // Bias address scaled by BPE
v_add_lshl_u32 v13, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v13, v6, v13, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt lgkmcnt(0)                               // wait for Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+7], v9, v[vgprValuC+7]       // C += bias
v_min_f32 v[vgprValuC+7], s[sgpractivationBeta], v[vgprValuC+7] // min(x, beta)
v_max_f32 v[vgprValuC+7], s[sgpractivationAlpha], v[vgprValuC+7] // max(alpha, min(x, beta))
buffer_store_dword v7, v11, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_add_f32 v[vgprValuC+8], v9, v[vgprValuC+8]       // C += bias
v_min_f32 v[vgprValuC+8], s[sgpractivationBeta], v[vgprValuC+8] // min(x, beta)
v_max_f32 v[vgprValuC+8], s[sgpractivationAlpha], v[vgprValuC+8] // max(alpha, min(x, beta))
buffer_store_dword v8, v13, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
label_Activation_End_3:
s_branch label_GW_End_2                            // jump to end
label_GW_B1_GSU1:
label_GW_B1_FD0_GSU1:

/* Edge/NonEdge store path check (M): Size % 32 > 0 -> Edge store; else -> NonEdge store */
s_and_b32 s28, 31, s[sgprSizeI]                    // s28 = s[sgprSizeI] % 32
s_add_u32 s29, -0x1, s[sgprNumWorkGroups0]
s_cmp_ge_u32 s[sgprWorkGroup0], s29                // wg0 >= nwg0-1 ?
s_cselect_b32 s28, s28, 0                          // set rem
s_cmpk_gt_u32 s28, 0                               // rem > 0
s_cbranch_scc1 label_GW_B1_FD0_VW1_GSU1_Else       // jump if edges required

/* Edge/NonEdge store path check (N (isSize1)): Size % 32 > 0 -> Edge store; else -> NonEdge store */
s_and_b32 s28, 31, s[sgprSizeJ]                    // s28 = s[sgprSizeJ] % 32
s_add_u32 s29, -0x1, s[sgprNumWorkGroups1]
s_cmp_ge_u32 s[sgprWorkGroup1], s29                // wg1 >= nwg1-1
s_cselect_b32 s28, s28, 0                          // set rem
s_cmpk_gt_u32 s28, 0                               // rem > 0
s_cbranch_scc1 label_GW_B1_FD0_VW1_GSU1_Then       // jump if edges required
label_GW_B1_FD0_VW1_GSU1_NonEdge:

/* edge=0, allocate 2 sgpr. perBatchTmpS=2 perBatchMaskS=0 perElementMaskS=0 elementsPerBatch=2 */
s_cmpk_eq_u32 s[sgprActivationType], 0             // activationType == 0
s_cbranch_scc1 label_Activation_None_Beta_1        // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 3             // activationType == 3
s_cbranch_scc1 label_Activation_Gelu_Beta_1        // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 5             // activationType == 5
s_cbranch_scc1 label_Activation_Relu_Beta_1        // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 6             // activationType == 6
s_cbranch_scc1 label_Activation_Sigmoid_Beta_1     // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 11            // activationType == 11
s_cbranch_scc1 label_Activation_Silu_Beta_1        // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 13            // activationType == 13
s_cbranch_scc1 label_Activation_Clamp_Beta_1       // Branch if true
label_Activation_None_Beta_1:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_add_lshl_u32 v8, v2, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta_1
label_Activation_Gelu_Beta_1:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_add_lshl_u32 v8, v2, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+10]          // k1 * x
v_fma_f32 v4, v[vgprValuC+10], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+10], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+11]          // k1 * x
v_fma_f32 v4, v[vgprValuC+11], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+11], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+10]          // k1 * x
v_fma_f32 v4, v[vgprValuC+10], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+10], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+10], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+11]          // k1 * x
v_fma_f32 v4, v[vgprValuC+11], v4, 1.0             // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+11], v4                  // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+11], 0.5, v4                 // 0.5 * x * (1 + tanh(...))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta_1
label_Activation_Relu_Beta_1:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_add_lshl_u32 v8, v2, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_max_f32 v[vgprValuC+10], v[vgprValuC+10], 0      // x = max(0, x)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_max_f32 v[vgprValuC+11], v[vgprValuC+11], 0      // x = max(0, x)
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_max_f32 v[vgprValuC+10], v[vgprValuC+10], 0      // x = max(0, x)
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_max_f32 v[vgprValuC+11], v[vgprValuC+11], 0      // x = max(0, x)
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta_1
label_Activation_Sigmoid_Beta_1:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_add_lshl_u32 v8, v2, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_mul_f32 v[vgprValuC+10], 0xbfb8aa3b, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+10], v[vgprValuC+10]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+10], 1.0, v[vgprValuC+10]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+10], v[vgprValuC+10]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_mul_f32 v[vgprValuC+11], 0xbfb8aa3b, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+11], v[vgprValuC+11]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+11], 1.0, v[vgprValuC+11]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+11], v[vgprValuC+11]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_mul_f32 v[vgprValuC+10], 0xbfb8aa3b, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+10], v[vgprValuC+10]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+10], 1.0, v[vgprValuC+10]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+10], v[vgprValuC+10]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_mul_f32 v[vgprValuC+11], 0xbfb8aa3b, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+11], v[vgprValuC+11]         // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+11], 1.0, v[vgprValuC+11]    // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+11], v[vgprValuC+11]         // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta_1
label_Activation_Silu_Beta_1:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_add_lshl_u32 v8, v2, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+10], v[vgprValuC+10], v4     // x / (1 + exp(-x))
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+11], v[vgprValuC+11], v4     // x / (1 + exp(-x))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+10] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+10], v[vgprValuC+10], v4     // x / (1 + exp(-x))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+11] //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+11], v[vgprValuC+11], v4     // x / (1 + exp(-x))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta_1
label_Activation_Clamp_Beta_1:
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_add_lshl_u32 v8, v2, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s12, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v9, v0, s12
v_lshlrev_b32 v9, 0x2, v9                          // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_add_lshl_u32 v7, v3, v0, 2                       // optSingleColVgpr scaleToBpe: sharedAddrVgpr <- cinRowPtr + coord0, scaled by BPE. BSHERE:coord0=0, coord0Vgpr=0 (multiple bpe)
v_accvgpr_read_b32 v[vgprValuC+10], acc0           // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+11], acc1           // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_min_f32 v[vgprValuC+10], s[sgpractivationBeta], v[vgprValuC+10] // min(x, beta)
v_max_f32 v[vgprValuC+10], s[sgpractivationAlpha], v[vgprValuC+10] // max(alpha, min(x, beta))
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_min_f32 v[vgprValuC+11], s[sgpractivationBeta], v[vgprValuC+11] // min(x, beta)
v_max_f32 v[vgprValuC+11], s[sgpractivationAlpha], v[vgprValuC+11] // max(alpha, min(x, beta))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=1 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Mask optSrdIncForRow=1 factorDim=0 */

/******************************************/
/* Global Write Beta Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v12, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
ds_read_b32 v13, v9 offset:0                       // load Bias
ds_read_b32 v14, v9 offset:1024                    // load scaleAlpha
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
s_lshl_b32 s12, s[sgprStrideC1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdC+0], s[sgprSrdC+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdC+1], s[sgprSrdC+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_load_dword v15, v8, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
v_accvgpr_read_b32 v[vgprValuC+10], acc2           // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+11], acc3           // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_pk_mul_f32 v[vgprValuC+10:vgprValuC+10+1], s[sgprAlpha:sgprAlpha+1], v[vgprValuC+10:vgprValuC+10+1] op_sel_hi:[0,1,1] // *= alpha (pk)

/* apply mask, calc new C and issue writes */

s_waitcnt lgkmcnt(0), vmcnt(1)                     // vlcnt(1) = 2 - 1 (beta) vscnt(0) dscnt(0) = 2 - 1 (bias) - 1 (scaleAlphaVec) (interleaved)
v_mul_f32 v[vgprValuC+10], v14, v[vgprValuC+10]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+10], v12, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+10], v13, v[vgprValuC+10]    // C += bias
v_min_f32 v[vgprValuC+10], s[sgpractivationBeta], v[vgprValuC+10] // min(x, beta)
v_max_f32 v[vgprValuC+10], s[sgpractivationAlpha], v[vgprValuC+10] // max(alpha, min(x, beta))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v10, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D

s_waitcnt vmcnt(1)                                 // vlcnt(0) = 2 - 2 (beta) vscnt(1) (interleaved)
v_mul_f32 v[vgprValuC+11], v14, v[vgprValuC+11]    // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+11], v15, s[sgprBeta]       // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+11], v13, v[vgprValuC+11]    // C += bias
v_min_f32 v[vgprValuC+11], s[sgpractivationBeta], v[vgprValuC+11] // min(x, beta)
v_max_f32 v[vgprValuC+11], s[sgpractivationAlpha], v[vgprValuC+11] // max(alpha, min(x, beta))
s_lshl_b32 s12, s[sgprStrideD1J], 2                // incToNextRow(1): Scale by BPE
s_add_u32 s[sgprSrdD+0], s[sgprSrdD+0], s12        // incToNextRow(1): gra SRD += inc(lower)
s_addc_u32 s[sgprSrdD+1], s[sgprSrdD+1], 0         // incToNextRow(1): gra SRD += inc(upper)
buffer_store_dword v11, v7, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
label_Activation_End_Beta_1:
s_branch label_GW_End_2                            // jump to end
label_GW_B1_FD0_VW1_GSU1_NonEdgeEnd:
label_GW_B1_FD0_VW1_GSU1_Else:
label_GW_B1_FD0_VW1_GSU1_Then:

/* edge=1, allocate 6 sgpr. perBatchTmpS=4 perBatchMaskS=2 perElementMaskS=0 elementsPerBatch=2 */
s_cmpk_eq_u32 s[sgprActivationType], 0             // activationType == 0
s_cbranch_scc1 label_Activation_None_Beta          // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 3             // activationType == 3
s_cbranch_scc1 label_Activation_Gelu_Beta          // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 5             // activationType == 5
s_cbranch_scc1 label_Activation_Relu_Beta          // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 6             // activationType == 6
s_cbranch_scc1 label_Activation_Sigmoid_Beta       // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 11            // activationType == 11
s_cbranch_scc1 label_Activation_Silu_Beta          // Branch if true
s_cmpk_eq_u32 s[sgprActivationType], 13            // activationType == 13
s_cbranch_scc1 label_Activation_Clamp_Beta         // Branch if true
label_Activation_None_Beta:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta
label_Activation_Gelu_Beta:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+7]           // k1 * x
v_fma_f32 v4, v[vgprValuC+7], v4, 1.0              // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+7], v4                   // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+7], v4                   // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+7], 0.5, v4                  // 0.5 * x * (1 + tanh(...))
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+8]           // k1 * x
v_fma_f32 v4, v[vgprValuC+8], v4, 1.0              // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+8], v4                   // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+8], v4                   // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+8], 0.5, v4                  // 0.5 * x * (1 + tanh(...))
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+7]           // k1 * x
v_fma_f32 v4, v[vgprValuC+7], v4, 1.0              // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+7], v4                   // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+7], v4                   // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+7], 0.5, v4                  // 0.5 * x * (1 + tanh(...))
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_mul_f32 v4, 0x3d372713, v[vgprValuC+8]           // k1 * x
v_fma_f32 v4, v[vgprValuC+8], v4, 1.0              // 1 + (k1 * x * x)
v_mul_f32 v4, v[vgprValuC+8], v4                   // x * (1 + k1 * x * x)
v_mul_f32 v4, 0x40135761, v4                       //  (fused 2.302208)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // e^2x + 1
v_rcp_f32 v4, v4                                   // 1 / (e^2x + 1)
s_nop 0                                            // 1 wait states
v_fma_f32 v4, -2.0, v4, 2.0                        //  ( + 1 (fused))
v_mul_f32 v4, v[vgprValuC+8], v4                   // x * (1 + tanh(...))
v_mul_f32 v[vgprValuC+8], 0.5, v4                  // 0.5 * x * (1 + tanh(...))
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta
label_Activation_Relu_Beta:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_max_f32 v[vgprValuC+7], v[vgprValuC+7], 0        // x = max(0, x)
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_max_f32 v[vgprValuC+8], v[vgprValuC+8], 0        // x = max(0, x)
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_max_f32 v[vgprValuC+7], v[vgprValuC+7], 0        // x = max(0, x)
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_max_f32 v[vgprValuC+8], v[vgprValuC+8], 0        // x = max(0, x)
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta
label_Activation_Sigmoid_Beta:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_mul_f32 v[vgprValuC+7], 0xbfb8aa3b, v[vgprValuC+7] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+7], v[vgprValuC+7]           // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+7], 1.0, v[vgprValuC+7]      // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+7], v[vgprValuC+7]           // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_mul_f32 v[vgprValuC+8], 0xbfb8aa3b, v[vgprValuC+8] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+8], v[vgprValuC+8]           // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+8], 1.0, v[vgprValuC+8]      // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+8], v[vgprValuC+8]           // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_mul_f32 v[vgprValuC+7], 0xbfb8aa3b, v[vgprValuC+7] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+7], v[vgprValuC+7]           // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+7], 1.0, v[vgprValuC+7]      // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+7], v[vgprValuC+7]           // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_mul_f32 v[vgprValuC+8], 0xbfb8aa3b, v[vgprValuC+8] //  (fused -1.442695)
v_exp_f32 v[vgprValuC+8], v[vgprValuC+8]           // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v[vgprValuC+8], 1.0, v[vgprValuC+8]      // 1 + exp(-x)
v_rcp_f32 v[vgprValuC+8], v[vgprValuC+8]           // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta
label_Activation_Silu_Beta:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+7]  //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+7], v[vgprValuC+7], v4       // x / (1 + exp(-x))
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+8]  //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+8], v[vgprValuC+8], v4       // x / (1 + exp(-x))
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+7]  //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+7], v[vgprValuC+7], v4       // x / (1 + exp(-x))
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_mul_f32 v4, -1.4426950408889634, v[vgprValuC+8]  //  (fused -1.442695)
v_exp_f32 v4, v4                                   // exp step 2
s_nop 0                                            // 1 wait states
v_add_f32 v4, 1.0, v4                              // 1 + exp(-x)
v_rcp_f32 v4, v4                                   // 1 / (1 + exp(-x))
s_nop 0                                            // 1 wait states
v_mul_f32 v[vgprValuC+8], v[vgprValuC+8], v4       // x / (1 + exp(-x))
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
s_branch label_Activation_End_Beta
label_Activation_Clamp_Beta:
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #0 (d1,d0,vc1,vc0) = */
/*    (0,0,0,0:vw1); (0,0,1,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,0,0,0) */
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
s_waitcnt lgkmcnt(0)                               // Wait for LDS write
s_barrier                                          // LDS write barrier
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,1,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc0            // copy acc to vreg[0]
v_accvgpr_read_b32 v[vgprValuC+8], acc1            // copy acc to vreg[1]

/* rC *= alpha batchElements=[(0, 0, 0, 0), (0, 0, 1, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_min_f32 v[vgprValuC+7], s[sgpractivationBeta], v[vgprValuC+7] // min(x, beta)
v_max_f32 v[vgprValuC+7], s[sgpractivationAlpha], v[vgprValuC+7] // max(alpha, min(x, beta))
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_min_f32 v[vgprValuC+8], s[sgpractivationBeta], v[vgprValuC+8] // min(x, beta)
v_max_f32 v[vgprValuC+8], s[sgpractivationAlpha], v[vgprValuC+8] // max(alpha, min(x, beta))
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
/* optSingleColVgpr=0 optSharedColVgpr=0 optSGPRUsage=BufferLoad_Edge_Mask optSrdIncForRow=0 factorDim=0 */

/******************************************/
/* Global Write Beta Edge Batch #1 (d1,d0,vc1,vc0) = */
/*    (0,0,2,0:vw1); (0,0,3,0:vw1)        */
/******************************************/

/* calc coords, apply mask, and issue loads (if necessary) */
v_mov_b32 v6, BufferOOB
/* (d1,vc1,d0,vc0)=(0,2,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v12, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v9, v12, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v13, v0, s58
v_lshlrev_b32 v13, 0x2, v13                        // Bias address scaled by BPE
ds_read_b32 v10, v13 offset:0                      // load Bias
ds_read_b32 v11, v13 offset:1024                   // load scaleAlpha
v_add_lshl_u32 v12, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v12, v6, v12, s[62:63]               // LDD clip if OOB. offset
/* (d1,vc1,d0,vc0)=(0,3,0,0) */
v_add_co_u32 v1, vcc, v1, 1                        // coord1.1: coord1Vgpr += d1*sg1*VW + vc1

/* Fix for UseInitialStridesCD, emitAddressSetupCode */
v_add_u32 v2, v2, s[sgprStrideC1J]                 // ROWINC- Move cinRowPtr to next row
v_add_u32 v3, v3, s[sgprStrideD1J]                 // Move coutRowPtrD to next row
v_cmp_lt_u32 s[58:59], v0, s[sgprSizeI]            // coord0 < size0
v_cmp_lt_u32 s[62:63], v1, s[sgprSizeJ]            // coord1 < size1
s_and_b64 s[62:63], s[58:59], s[62:63]             // in0 && in1
v_add_lshl_u32 v15, v2, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDC clip if OOB. offset
buffer_load_dword v14, v15, s[sgprSrdC:sgprSrdC+3], 0 offen offset:0 // load C
s_mul_i32 s58, 32, s[sgprWorkGroup0]               // wgp0 * MT0
v_sub_u32 v16, v0, s58
v_lshlrev_b32 v16, 0x2, v16                        // Bias address scaled by BPE
v_add_lshl_u32 v15, v3, v0, 2                      // scaleToBpe: accumulate d0 lower and *= bpe into Cin addr (multiple bpe)
v_cndmask_b32 v15, v6, v15, s[62:63]               // LDD clip if OOB. offset
v_accvgpr_read_b32 v[vgprValuC+7], acc2            // copy acc to vreg[2]
v_accvgpr_read_b32 v[vgprValuC+8], acc3            // copy acc to vreg[3]

/* rC *= alpha batchElements=[(0, 0, 2, 0), (0, 0, 3, 0)] */
v_mul_f32 v[vgprValuC+7], s[sgprAlpha], v[vgprValuC+7] // *= alpha
v_mul_f32 v[vgprValuC+8], s[sgprAlpha], v[vgprValuC+8] // *= alpha
s_waitcnt 0                                        // wait for Beta, Bias LDS, ScaleAlphaVec

/* apply mask, calc new C and issue writes */
v_mul_f32 v[vgprValuC+7], v11, v[vgprValuC+7]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+7], v9, s[sgprBeta]         // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+7], v10, v[vgprValuC+7]      // C += bias
v_min_f32 v[vgprValuC+7], s[sgpractivationBeta], v[vgprValuC+7] // min(x, beta)
v_max_f32 v[vgprValuC+7], s[sgpractivationAlpha], v[vgprValuC+7] // max(alpha, min(x, beta))
buffer_store_dword v7, v12, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
v_mul_f32 v[vgprValuC+8], v11, v[vgprValuC+8]      // *= ScaleAlphaVecVMul
v_fmac_f32 v[vgprValuC+8], v14, s[sgprBeta]        // finalSum = sum*alpha + C*beta
v_add_f32 v[vgprValuC+8], v10, v[vgprValuC+8]      // C += bias
v_min_f32 v[vgprValuC+8], s[sgpractivationBeta], v[vgprValuC+8] // min(x, beta)
v_max_f32 v[vgprValuC+8], s[sgpractivationAlpha], v[vgprValuC+8] // max(alpha, min(x, beta))
buffer_store_dword v8, v15, s[sgprSrdD:sgprSrdD+3], 0 offen offset:0 // store D
s_nop 0                                            // 1 wait state required when next inst writes vgprs held by previous dwordx4 store inst
label_Activation_End_Beta:
s_branch label_GW_End_2                            // jump to end
label_GW_End_2:
label_KernelEnd:
s_endpgm                                           // Kernel End
label_ASM_End:  /// The end of the kernel
