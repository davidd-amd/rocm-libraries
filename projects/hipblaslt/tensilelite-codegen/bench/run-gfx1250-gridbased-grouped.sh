#!/usr/bin/env bash
# Copyright Advanced Micro Devices, Inc., or its affiliates.
# SPDX-License-Identifier: MIT
set -euo pipefail

fail() {
    printf '%s\n' "$*" >&2
    exit 1
}

layout=kn
precision=hss
m_contiguous_a=0
row0=0
row0_vector_output=0
row0_clipped_spatial=0
benchmark=--gfx1250-gridbased
case ${1-} in
    --kk|--mk|--mn)
        layout=${1#--}
        benchmark+=-$layout
        if [[ $layout != kk ]]; then m_contiguous_a=1; fi
        shift ;;
    --kn-row0|--kn-row0-vector-output|--kn-row0-clipped-spatial|--mn-row0-clipped-spatial|--mk-row0-clipped-spatial|--kk-row0-device-alpha)
        case $1 in
            --kk-row0-device-alpha) layout=kk-row0 ;;
            --mk-row0-clipped-spatial) layout=mk-row0 ;;
            --mn-row0-clipped-spatial) layout=mn-row0 ;;
            *) layout=kn-row0 ;;
        esac
        benchmark+=-$layout
        row0=1
        case $1 in
            --kn-row0-vector-output) row0_vector_output=1 ;;
            --*-row0-clipped-spatial|--kk-row0-device-alpha) row0_clipped_spatial=1 ;;
        esac
        shift ;;
esac
if [[ ${1-} == --hhs ]]; then
    (( ! row0 )) || fail "The 256x128 comparison requires the pinned HSS row"
    precision=hhs
    benchmark+=-hhs
    shift
fi
clipped_k=0
clipped_spatial=0
case ${1-} in
    --clipped-k)
        [[ $layout == kn && $precision == hhs ]] || fail "The clipped K comparison requires the pinned K/N HHS row"
        clipped_k=1
        benchmark+=-clipped-k
        shift ;;
    --clipped-spatial)
        (( ! row0 )) || fail "The spatially clipped comparison requires a pinned 32x32 grouped row"
        clipped_spatial=1
        if [[ $layout == kn && $precision == hhs ]]; then clipped_k=1; fi
        benchmark+=-clipped-spatial
        shift ;;
esac
check_mixed_epilogue=$m_contiguous_a
if [[ $precision == hhs ]] || (( clipped_spatial )); then check_mixed_epilogue=1; fi
throughput=0
if [[ ${1-} == --throughput ]]; then
    (( ! row0 )) || fail "The 256x128 comparison uses the row-0 grouped fixtures"
    (( ! clipped_k && ! clipped_spatial )) || fail "The clipped Tensor DMA comparison uses its grouped fixtures"
    benchmark+=-throughput
    throughput=1
    shift
elif (( row0_clipped_spatial )); then
    benchmark+=-clipped-spatial-grouped
elif (( row0_vector_output )); then
    benchmark+=-vector-output
else
    benchmark+=-grouped
fi
declare -Ar kn_clipped_images=(
    [scalar/off]=878192488e5d7ed5804ae058aa25d58f8c5e9dac796f767d71479577ff1311da
    [scalar/on]=77e95b1d0b680b7720aa8146e95e751ac1b6b0152cf16fa46c6fb7a4b0c6e0ff
    [tensor-ab-depth-loop/off]=a93d3cfa415f2b6f90d38260054656963d61688ee257333194b40007d6720656
    [tensor-ab-depth-loop/on]=56eda7fc6fd58463caf243b61ac76ea0bea22d68002290a533cc50f50123ccba
    [tensor-ab-depth-loop-clipped-spatial/off]=921d337c314799ffd5777acf83592f012c1e630b8ea6a30eb244af4f65d2ba68
    [tensor-ab-depth-loop-clipped-spatial/on]=d96e0973eecf213aa8419c96974b1f61b8041858ed78031297dca834e67f49f5
)
declare -Ar kk_images=(
    [kk-tensor-ab-depth-loop-clipped-spatial/off]=7a16f31b4a1cf1151c2ac86033a3ef729f17fc2654dd19a1476c9e44136ba293
    [kk-tensor-ab-depth-loop-clipped-spatial/on]=dc6a6c5f9642e2abf72f5f9e18113ae52f81905a9378d1803877cf66d8cd9dd3
    [kk-scalar/off]=a994d8d31e8243558229e5ed67a1f22f5921f393c51f66b4ec629f70508c3e25
    [kk-scalar/on]=d2a726ca848f0ff2b0dd251c218376b353d386dd5470e3fcd9747450e41bfd7f
    [kk-tensor-ab-depth-loop/off]=7a27e53738cd2875c8e0c8512f5205ecee883b4d03fef7bfb0209a2b23593dab
    [kk-tensor-ab-depth-loop/on]=f9e9f46ccbc3f34a0c75c7f3d0d5d8645ee7dad063cde58992ec153025b3bc0d
    [kk-tensor-ab-depth-overlap/off]=93c256930d27ea6597d73380f27fd9c4916bebc01abb249a86ff245e04d8f862
    [kk-tensor-ab-depth-overlap/on]=9dc58360246596db5955bbcf9dc62be7891f257961f7107b0af37819a439483e
)
declare -Ar hhs_images=(
    [kn-hhs-scalar/off]=a1c7ad28d4d16ffc93ce7266a23fbf9330795f087e82dd22e3cd800bf18494a6
    [kn-hhs-scalar/on]=ded419d2e780e2ccd29572dfdd077cdb3e8144444259f9c8d64de1cd7442ef00
    [kn-hhs-tensor-ab-depth-loop/off]=ef9495f376d19df2343d2e6770d3ec6562b5da28652a8c9be89a3d4227990067
    [kn-hhs-tensor-ab-depth-loop/on]=5312c4387d20e68164e253d16f802a0d6c6881fd108508bf5bbce0cc25efbcae
    [kn-hhs-tensor-ab-depth-loop-clipped-k/off]=9b40d256435af2073a95ebe3fcc9a40d56e8cf903436196df3d2f9db31258769
    [kn-hhs-tensor-ab-depth-loop-clipped-k/on]=07568d18447b6db331401a63fd5c5d1aabd7682e878477a62ccdf88990eeac04
    [kn-hhs-tensor-ab-depth-loop-clipped-spatial/off]=502ef1dec8f492b339816541ae021cb72abc0d51cbe094c2c01af1c5ebdac6f6
    [kn-hhs-tensor-ab-depth-loop-clipped-spatial/on]=ad295e28833c8cb5ac58fa140dbed8151a4241cfa256a06d88e8854a7713224f
    [kk-hhs-scalar/off]=466aa98b96470ea3e7c95d963fb85dcc368d8ad615d11537e26f6671f2eea1cf
    [kk-hhs-scalar/on]=491efd45d46a1cfe472c2446f110acb21fd609b9e2119a922aeda6032c1e8d07
    [kk-hhs-tensor-ab-depth-loop/off]=99c56f64eeab5d2e69b1034c0976c28cb7204e7ef55ee3fca383de87eb86fdb7
    [kk-hhs-tensor-ab-depth-loop/on]=dcd1430d59878b2ee19d9c250248aa98c145168d8713fd23776bac3e84e56e5e
    [kk-hhs-tensor-ab-depth-loop-clipped-spatial/off]=d7e00e7ecb7258a9f80f06f4e3c91441625820b7815fe85ea6fb55dedbdc78e7
    [kk-hhs-tensor-ab-depth-loop-clipped-spatial/on]=b68d666ee6b8479503296377c6b352a258208e08c54cb1c7f7e902bde2b48b18
    [mk-hhs-scalar/off]=63bd6f7c733cd61dbb630a026f73e5ee9f6fdaf50805035564a70e1cbd2bb172
    [mk-hhs-scalar/on]=6d30275470aa334b99dbdab67a52ce93854c63234706f8ea964ec8ef43df59a3
    [mk-hhs-tensor-ab-depth-loop/off]=22277283008e39309fdddeeb6d3434ce2c311c0243440c7ba10a4dcb30087d01
    [mk-hhs-tensor-ab-depth-loop/on]=fa4a888f4339f1ca5259bf2ab6ccffc2f2f0a64ede6c575f0b2a139aba06a989
    [mk-hhs-tensor-ab-depth-loop-clipped-spatial/off]=dd73801469b4eedf24b1381e1a8b417d921377ff16e3bc4f8983ddd763acf5b6
    [mk-hhs-tensor-ab-depth-loop-clipped-spatial/on]=862afb96f3587ffc40995f891c3dd00d63e28f15ff390e50081a1ab1641f9ed2
    [mn-hhs-tensor-ab-depth-loop-clipped-spatial/off]=831a2837b9493fcaa37b33ebfce0d1c98c0f7c0977b6ea91f16b45f451a00815
    [mn-hhs-tensor-ab-depth-loop-clipped-spatial/on]=d585bfbb2e71510ee42429c84b0f844d5487942fcb9b73085e6a224ec9e2eb54
    [mn-hhs-scalar/off]=c91c933bd62dac1e1ad88ca4729fd86f8740f94c3012d1c1d76b93c4aba9751b
    [mn-hhs-scalar/on]=19c697062b672317e625b2c4a97bbadcde0dab732004b0a01784aa350e791158
    [mn-hhs-tensor-ab-depth-loop/off]=c010a9fa99e495eb5dd2c08a54a33680bc2790057a39776a356551f957bf9744
    [mn-hhs-tensor-ab-depth-loop/on]=15ba3038c75080fb2984bbf28f1d86368cca4f96d57596adf7b4ff4e0d55f45c
)
declare -Ar m_contiguous_images=(
    [mk-tensor-ab-depth-loop-clipped-spatial/off]=dc0902cbe920b8d36e939f8acdfd60561c8deeb0ae531b7753dda29b11c9d703
    [mk-tensor-ab-depth-loop-clipped-spatial/on]=65f5f3a6621ad414203a66b29e5af0c88c4d9e51ee99c66bcc344291504f909c
    [mn-tensor-ab-depth-loop-clipped-spatial/off]=0b75b96fe0f245572b9398f5151ecbafe0fdff09bb0ff084908f1dad584730b0
    [mn-tensor-ab-depth-loop-clipped-spatial/on]=57a2f55adc35ad356dc021e4a79e9746416cdfe0721936b385099fb0b308699e
    [mk-scalar/off]=2d888ff894dd2fffd76a8f958f3997e12ebb79dc398ad4e1dc7267bb126941e1
    [mk-scalar/on]=b28decfd767a067b70d77c6c71008742b4ff3983299ef0d522307c5b6302e104
    [mk-tensor-ab-depth-loop/off]=75919e56aed9e237bf4918c5016d865699ed06cec2a040ec3a127e07bf103bd8
    [mk-tensor-ab-depth-loop/on]=c5dd31ff66a05d22c02325bf0ceb9528d147a483910f9e6dd0371e1b3d46afc2
    [mn-scalar/off]=977f5d5a1c6190ce3ff89b309593c73f06124e72954fcb4d6f1d79a556c04ca9
    [mn-scalar/on]=cec3a0419a388c6bf77953d5d3224f3c9af0c0ee2de078b9e100df0527f82f2b
    [mn-tensor-ab-depth-loop/off]=90d0fd52cf3013c4a9794f6fb987470d086c18cf2ec2b6b72e78cdb804f8d1b5
    [mn-tensor-ab-depth-loop/on]=9c0bf5953db16e63d96f07efd27043df87b593c3cadaca1643372fd2409a401b
)
declare -Ar row0_images=(
    [kk-row0-tensor-clipped-spatial-vector-output/off]=9bc248865c7759e5b71136d4460013e04a554cf780bc2dabe740fa0857b17079
    [kk-row0-tensor-clipped-spatial-vector-output/on]=41923296a12a8de8e4906489fe3cd4c33651d1ada4e30ba247a4326a7d08e400
    [mk-row0-tensor-clipped-spatial-vector-output/off]=8bd745a01296dc4a18a6a72effe1b31a7f852a62e12494d13f96a1b84696150d
    [mk-row0-tensor-clipped-spatial-vector-output/on]=e7c43a256ad299fffc264c6ea0f8dce5f8894239cb6a8716de65a8f585dd1004
    [mn-row0-tensor-clipped-spatial-vector-output/off]=f8f921794638e068e5c767340d7caeb7190a3847808d7b992d14b3e6bb33829d
    [mn-row0-tensor-clipped-spatial-vector-output/on]=2b52c503e1ef0bc7d2620cfad44bda7f7eb71a33a55bb0218d03e78ad395e1e0
    [kn-row0-tensor-clipped-spatial/off]=464c21060c8a67d03e2ec88a188a6fc25fffe5afb37ea5313870711fd5bff686
    [kn-row0-tensor-clipped-spatial/on]=ad22dc894593a83150f74b7da4757f57f5de459af1aec56d8ac60cab06362d5f
    [kn-row0-tensor-clipped-spatial-vector-output/off]=7b9c8879b24b27d79715ad2c88cf092849db6d30b74a24c2865cfb108655666d
    [kn-row0-tensor-clipped-spatial-vector-output/on]=9b22a4be15303cdad45baf8c80f8ba179eba1a3ca4cef792bff6b64df2ab19ef
    [kn-row0-scalar/off]=ff5d34ab179391b0439eed44ff03c8543410436590f644092bc2e61cf49b470a
    [kn-row0-scalar/on]=f0a0091b4f984c6184c7d8e60c3b59769a601a055c6e9897e96979c6d8ea0495
    [kn-row0-tensor-ab-depth-loop/off]=471ff32dfdc6e4f44fc0bf4a07589101de478553d9eb9037eca606cace07c699
    [kn-row0-tensor-ab-depth-loop/on]=d1fd9552b2f1325b8215765e2c925f5489af13e3f25d79c1780f03019c4e0f82
    [kn-row0-tensor-vector-output/off]=7b00462bd103fa922e676fbe843c974c0cf71ae4faf8393e8b9e0ec8e29b0fac
    [kn-row0-tensor-vector-output/on]=711003fc5d2e6373de914ec081e9091461f01e4efba758aa1844759bb0789621
)

cache_value() {
    awk -v key="$2" -v fallback="${3-}" '
        index($0, key ":") == 1 { sub(/^[^=]*=/, ""); value=$0; ++n }
        END {
            if (n == 1) print value
            else if (n == 0 && fallback != "") print fallback
            else exit 1
        }
    ' "$1"
}

declare -a runs
declare -A generators builds
matrix=
if [[ $# == 2 && $1 == --staging-matrix ]]; then
    matrix=$(realpath -e "$2")
    declare -A expected_staging=(
        [scalar]=scalar [direct]=wide-transpose [b-only]=wide-lds-transpose [a-plus-b]=wide-lds-transpose
        [tensor-b-step]=scalar [tensor-b-depth]=scalar [tensor-ab-depth]=scalar [tensor-ab-depth-loop]=scalar
        [tensor-ab-depth-overlap]=scalar
        [kk-scalar]=scalar [kk-tensor-ab-depth-loop]=scalar [kk-tensor-ab-depth-overlap]=scalar
    )
    while IFS=$'\t' read -r arm mode build || [[ -n "$arm$mode$build" ]]; do
        [[ $arm == profile && $mode == lto && $build == build ]] && continue
        case $layout/$precision/$arm in
            kn/hss/scalar|kn/hss/direct|kn/hss/b-only|kn/hss/a-plus-b|kn/hss/tensor-b-step|kn/hss/tensor-b-depth|\
            kn/hss/tensor-ab-depth|kn/hss/tensor-ab-depth-loop|kn/hss/tensor-ab-depth-overlap|\
            kk/hss/kk-scalar|kk/hss/kk-tensor-ab-depth-loop|kk/hss/kk-tensor-ab-depth-overlap|\
            kn/hhs/kn-hhs-scalar|kn/hhs/kn-hhs-tensor-ab-depth-loop|\
            kk/hhs/kk-hhs-scalar|kk/hhs/kk-hhs-tensor-ab-depth-loop|\
            mk/hhs/mk-hhs-scalar|mk/hhs/mk-hhs-tensor-ab-depth-loop|\
            mn/hhs/mn-hhs-scalar|mn/hhs/mn-hhs-tensor-ab-depth-loop|\
            mk/hss/mk-scalar|mk/hss/mk-tensor-ab-depth-loop|mn/hss/mn-scalar|mn/hss/mn-tensor-ab-depth-loop|kn-row0/hss/kn-row0-scalar|kn-row0/hss/kn-row0-tensor-ab-depth-loop) ;;
            kn/hhs/kn-hhs-tensor-ab-depth-loop-clipped-k)
                (( clipped_k )) || fail "Select --clipped-k or --clipped-spatial for the clipped K profile" ;;
            kn/hhs/kn-hhs-tensor-ab-depth-loop-clipped-spatial|kk/hhs/kk-hhs-tensor-ab-depth-loop-clipped-spatial|\
            mk/hhs/mk-hhs-tensor-ab-depth-loop-clipped-spatial|mn/hhs/mn-hhs-tensor-ab-depth-loop-clipped-spatial)
                (( clipped_spatial )) || fail "Select --clipped-spatial for the spatially clipped profile" ;;
            kn/hss/tensor-ab-depth-loop-clipped-spatial|kk/hss/kk-tensor-ab-depth-loop-clipped-spatial|mk/hss/mk-tensor-ab-depth-loop-clipped-spatial|mn/hss/mn-tensor-ab-depth-loop-clipped-spatial)
                (( clipped_spatial )) || fail "Select --clipped-spatial for the spatially clipped profile" ;;
            mn-row0/hss/mn-row0-tensor-clipped-spatial-vector-output|mk-row0/hss/mk-row0-tensor-clipped-spatial-vector-output|\
            kk-row0/hss/kk-row0-tensor-clipped-spatial-vector-output) ;;
            kn-row0/hss/kn-row0-tensor-vector-output)
                (( row0_vector_output || row0_clipped_spatial )) ||
                    fail "Select --kn-row0-vector-output or --kn-row0-clipped-spatial for the vector output profile" ;;
            kn-row0/hss/kn-row0-tensor-clipped-spatial|kn-row0/hss/kn-row0-tensor-clipped-spatial-vector-output)
                (( row0_clipped_spatial )) || fail "Select --kn-row0-clipped-spatial for the spatial profile" ;;
            *) fail "Unknown staging profile: $arm for $layout" ;;
        esac
        [[ $mode == off || $mode == on ]] || fail "Unknown LTO mode for $arm: $mode"
        key=$arm/$mode
        [[ -n $build && -z ${builds[$key]-} ]] || fail "Missing or duplicate build for $key"
        builds[$key]=$(realpath -e "$build")
    done < "$matrix"
    if (( row0 )); then
        if [[ $layout == mn-row0 || $layout == mk-row0 || $layout == kk-row0 ]]; then
            arms=("$layout-tensor-clipped-spatial-vector-output")
            [[ ${#builds[@]} == 2 ]] || fail "$layout requires two LTO builds"
        elif (( row0_clipped_spatial )); then
            arms=(kn-row0-tensor-ab-depth-loop kn-row0-tensor-vector-output
                  kn-row0-tensor-clipped-spatial kn-row0-tensor-clipped-spatial-vector-output)
            [[ ${#builds[@]} == 8 ]] || fail "The row0 spatial comparison requires eight builds"
        else
            arms=(kn-row0-scalar kn-row0-tensor-ab-depth-loop)
            if (( row0_vector_output )); then arms+=(kn-row0-tensor-vector-output); fi
        fi
        optional_arms=()
        tensor_option=TL_LLVM_GFX1250_K1_256X128_TENSOR_DMA
        tensor_prefix=$layout-tensor-
        for arm in "${arms[@]}"; do expected_staging[$arm]=scalar; done
    elif [[ $precision == hss ]] && (( clipped_spatial )); then
        stem=
        if [[ $layout != kn ]]; then stem="$layout-"; fi
        tensor_prefix="${stem}tensor-"
        arms=("${stem}scalar" "${stem}tensor-ab-depth-loop" "${stem}tensor-ab-depth-loop-clipped-spatial")
        optional_arms=()
        case $layout in
            kn) tensor_option=TL_LLVM_GFX1250_K1_TENSOR_DMA ;;
            kk) tensor_option=TL_LLVM_GFX1250_K1_KK_TENSOR_DMA ;;
            mk|mn) tensor_option=TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA ;;
        esac
        [[ ${#builds[@]} == 6 ]] || fail "The HSS clipped comparison requires six builds"
        for arm in "${arms[@]}"; do expected_staging[$arm]=scalar; done
    elif [[ $precision == hhs ]] || (( m_contiguous_a )); then
        profile_prefix=$layout
        if [[ $precision == hhs ]]; then profile_prefix+=-hhs; fi
        arms=("$profile_prefix-scalar" "$profile_prefix-tensor-ab-depth-loop")
        if (( clipped_k )); then arms+=(kn-hhs-tensor-ab-depth-loop-clipped-k); fi
        if (( clipped_spatial )); then arms+=("$profile_prefix-tensor-ab-depth-loop-clipped-spatial"); fi
        optional_arms=()
        if (( m_contiguous_a )); then
            tensor_option=TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_TENSOR_DMA
        else
            tensor_option=TL_LLVM_GFX1250_K1_HHS_TENSOR_DMA
        fi
        tensor_prefix=$profile_prefix-tensor-
        for arm in "${arms[@]}"; do expected_staging[$arm]=scalar; done
    elif [[ $layout == kk ]]; then
        arms=(kk-scalar)
        optional_arms=(kk-tensor-ab-depth-loop kk-tensor-ab-depth-overlap)
        tensor_option=TL_LLVM_GFX1250_K1_KK_TENSOR_DMA
        tensor_prefix=kk-tensor-
    else
        arms=(scalar direct b-only a-plus-b)
        optional_arms=(tensor-b-step tensor-b-depth tensor-ab-depth tensor-ab-depth-loop tensor-ab-depth-overlap)
        tensor_option=TL_LLVM_GFX1250_K1_TENSOR_DMA
        tensor_prefix=tensor-
    fi
    for arm in "${optional_arms[@]}"; do
        if [[ -n ${builds[$arm/off]-} || -n ${builds[$arm/on]-} ]]; then arms+=("$arm"); fi
    done
    backend_opt=
    for arm in "${arms[@]}"; do
        for mode in off on; do
            key=$arm/$mode
            build=${builds[$key]-}
            [[ -n $build ]] || fail "Missing matrix build: $key"
            cache=$build/CMakeCache.txt
            [[ -f $cache ]] || fail "$key has no CMakeCache.txt: $build"
            [[ $(cache_value "$cache" TL_ENABLE_LLVM_LTO) == "${mode^^}" ]] ||
                fail "$key has the wrong TL_ENABLE_LLVM_LTO"
            [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_STAGING) == "${expected_staging[$arm]}" ]] ||
                fail "$key has the wrong TL_LLVM_GFX1250_K1_STAGING"
            cooperative=OFF
            if [[ $arm == a-plus-b ]]; then cooperative=ON; fi
            [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_COOPERATIVE_A OFF) == "$cooperative" ]] ||
                fail "$key has the wrong TL_LLVM_GFX1250_K1_COOPERATIVE_A"
            tensor=off
            default_tensor=off
            if [[ $precision == hhs ]] || (( m_contiguous_a || row0 )); then
                tensor=OFF
                default_tensor=OFF
                if [[ $arm == "$tensor_prefix"* ]]; then tensor=ON; fi
            elif [[ $arm == "$tensor_prefix"* ]]; then
                tensor=${arm#"$tensor_prefix"}
                tensor=${tensor%-clipped-spatial}
            fi
            [[ $(cache_value "$cache" "$tensor_option" "$default_tensor") == "$tensor" ]] ||
                fail "$key has the wrong $tensor_option"
            if [[ $precision == hss ]] && (( ! row0 )); then
                spatial=OFF
                if [[ $arm == *-clipped-spatial ]]; then spatial=ON; fi
                [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL OFF) == "$spatial" ]] ||
                    fail "$key has the wrong TL_LLVM_GFX1250_K1_HSS_CLIPPED_SPATIAL"
            fi
            if [[ $layout == kn && $precision == hhs ]]; then
                clip=OFF
                spatial=OFF
                case $arm in
                    kn-hhs-tensor-ab-depth-loop-clipped-k) clip=ON ;;
                    kn-hhs-tensor-ab-depth-loop-clipped-spatial) clip=ON; spatial=ON ;;
                esac
                [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K OFF) == "$clip" ]] ||
                    fail "$key has the wrong TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_K"
                [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL OFF) == "$spatial" ]] ||
                    fail "$key has the wrong TL_LLVM_GFX1250_K1_KN_HHS_CLIPPED_SPATIAL"
            fi
            if [[ $layout == kk && $precision == hhs ]]; then
                spatial=OFF
                if [[ $arm == kk-hhs-tensor-ab-depth-loop-clipped-spatial ]]; then spatial=ON; fi
                [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL OFF) == "$spatial" ]] ||
                    fail "$key has the wrong TL_LLVM_GFX1250_K1_KK_HHS_CLIPPED_SPATIAL"
            fi
            if [[ $precision == hhs ]] && (( m_contiguous_a )); then
                spatial=OFF
                if [[ $arm == "$profile_prefix-tensor-ab-depth-loop-clipped-spatial" ]]; then spatial=ON; fi
                [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL OFF) == "$spatial" ]] ||
                    fail "$key has the wrong TL_LLVM_GFX1250_K1_M_CONTIGUOUS_A_HHS_CLIPPED_SPATIAL"
            fi
            if [[ $layout == kk-row0 ]]; then
                [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_256X128_KK_DEVICE_ALPHA OFF) == ON ]] ||
                    fail "$key requires TL_LLVM_GFX1250_K1_256X128_KK_DEVICE_ALPHA=ON"
            fi
            if (( row0 )); then
                vector=OFF
                spatial=OFF
                case $arm in
                    kn-row0-tensor-vector-output) vector=ON ;;
                    kn-row0-tensor-clipped-spatial) spatial=ON ;;
                    *-row0-tensor-clipped-spatial-vector-output) spatial=ON; vector=ON ;;
                esac
                [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT OFF) == "$vector" ]] ||
                    fail "$key has the wrong TL_LLVM_GFX1250_K1_256X128_VECTOR_OUTPUT"
                [[ $(cache_value "$cache" TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL OFF) == "$spatial" ]] ||
                    fail "$key has the wrong TL_LLVM_GFX1250_K1_256X128_CLIPPED_SPATIAL"
            fi
            opt=$(cache_value "$cache" TL_LLVM_BACKEND_OPT_LEVEL) ||
                fail "$key has no TL_LLVM_BACKEND_OPT_LEVEL"
            if [[ -z $backend_opt ]]; then backend_opt=$opt; fi
            [[ $opt == "$backend_opt" ]] || fail "$key uses a different LLVM backend optimization level"
            generators[$key]=$build/generator-llvm-ordinary
            runs+=("$key")
        done
    done
elif [[ $# == 0 ]]; then
    (( ! row0 )) || fail "The 256x128 comparison requires --staging-matrix with labeled LTO builds"
    (( ! m_contiguous_a )) || fail "The M-contiguous A comparison requires --staging-matrix with labeled LTO builds"
    [[ $precision == hss ]] || fail "The HHS comparison requires --staging-matrix with labeled LTO builds"
    [[ $layout == kn ]] || fail "The K/K comparison requires --staging-matrix with labeled LTO builds"
    (( ! clipped_spatial )) || fail "Spatial clipping requires --staging-matrix with labeled LTO builds"
    : "${GENERATOR_LTO_OFF:?Set GENERATOR_LTO_OFF to the LTO-off generator-llvm-ordinary}"
    : "${GENERATOR_LTO_ON:?Set GENERATOR_LTO_ON to the LTO-on generator-llvm-ordinary}"
    runs=(off on)
    generators=([off]="$GENERATOR_LTO_OFF" [on]="$GENERATOR_LTO_ON")
else
    fail "Usage: $0 [--kk|--mk|--mn|--kn-row0|--kn-row0-vector-output|--kn-row0-clipped-spatial|--mn-row0-clipped-spatial|--mk-row0-clipped-spatial|--kk-row0-device-alpha] [--hhs] [--clipped-k|--clipped-spatial|--throughput] [--staging-matrix BUILDS.tsv]"
fi
for key in "${runs[@]}"; do
    [[ -x ${generators[$key]} ]] || fail "$key has no executable generator: ${generators[$key]}"
done

: "${ORIGINAL_HSACO:?Set ORIGINAL_HSACO to the pinned gfx1250 writer image for the selected row, layout and precision}"
bench_dir=$(cd "$(dirname "$0")" && pwd)
rocm=${ROCM_PATH:-/opt/rocm-7.2.4}
llvm=${LLVM_BIN:-$rocm/lib/llvm/bin}
host=${CXX:-/usr/bin/clang++-20}
out=$(mktemp -d "${RUN_ROOT:-${TMPDIR:-/tmp}}/gfx1250-gridbased-grouped.XXXXXX")
original=$(realpath -e "$ORIGINAL_HSACO")
export LD_LIBRARY_PATH="$rocm/lib:$rocm/lib64${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export HIP_VISIBLE_DEVICES=${HIP_DEVICE:-0}
printf 'Receipts in %s\n' "$out"
if [[ -n $matrix ]]; then
    cp -- "$original" "$out/original.hsaco"
    original=$out/original.hsaco
    cp -- "$matrix" "$out/builds.tsv"
    "$llvm/llvm-mc" --version > "$out/assembler.txt"
    "$llvm/ld.lld" --version > "$out/linker.txt"
fi
source_row=1
named_request=k1-gfx1250-gridbased-$layout-$precision
case $layout/$precision in
    kn/hss) native_digest=eafdb804d742e278f67f9c91801b2646e1e5ed2d345c74f6b0807c971c4a80cc ;;
    kk/hss) native_digest=04d008dbaa2a95d5c8b2dc6cfcf0118e20ceeb36224769221202763d9ddc99bf ;;
    kn/hhs) native_digest=ec803130260771aca13e6465b8b1dd4f8774e7165b6e4c0b38b606ce9f1ce926 ;;
    kk/hhs) native_digest=6a2dee3c7263f8f139caf7c5fe85c4f16e9437a98b598b4c1ce4ca587c0702d1 ;;
    mk/hss) native_digest=6a48c00079e3b4dd798bc4e4f04f4c3d87b04d5dbc7ffaae27a521899cc544c9 ;;
    mn/hss) native_digest=c9204d65b190e0b0e419fc3e6bfcec47d4a132020f3d28ad030490c609fe6e41 ;;
    mk/hhs) native_digest=888493566454f19831bf79a8220ecec0d7fb46e744eb840f03af4b474f9c6343 ;;
    mn/hhs) native_digest=d2c41242f6ab5b7cfd08c529bcb879d6c4fe9314254b5c57fe9e5e8caab50aa3 ;;
    kn-row0/hss)
        native_digest=96786ff11f8e53ffa62d3a9c2e0240836aa16c20c5214ad2a611c883b4e8d5dc
        source_row=0
        named_request=k1-gfx1250-gridbased-kn-256x128-hss ;;
    mn-row0/hss)
        native_digest=5047e911942aad28fba81a3f06192153eac94edbbaeb378d7d15ff1791ac46b4
        source_row=0
        named_request=k1-gfx1250-gridbased-mn-256x128-hss ;;
    kk-row0/hss)
        native_digest=516147aefe0816f1c24a435b5e77d9ae53eac3ff68152522440c680d2daf57f4
        source_row=0
        named_request=k1-gfx1250-gridbased-kk-256x128-hss ;;
    mk-row0/hss)
        native_digest=6bb7e300c13496d8372a824ba9600baf7b1cb36f06225599522eb3c33723db20
        source_row=0
        named_request=k1-gfx1250-gridbased-mk-256x128-hss ;;
esac
printf '%s  %s\n' "$native_digest" "$original" > "$out/expected-native.sha256"
sha256sum --check "$out/expected-native.sha256" || fail "Original image is not the pinned $layout ${precision^^} row $source_row"
"$host" --version > "$out/host-compiler.txt"
"$llvm/clang++" --version > "$out/device-compiler.txt"
git -C "$bench_dir" rev-parse HEAD > "$out/component-commit.txt"

if [[ -z ${K1_BENCH:-} ]]; then
    "$host" -std=c++20 -O2 -Wall -Wextra -Werror -D__HIP_PLATFORM_AMD__ \
        -isystem "$rocm/include" "$bench_dir/k1-bench.cpp" \
        -L"$rocm/lib" -L"$rocm/lib64" -lhipblaslt -lamdhip64 -o "$out/k1-bench"
    K1_BENCH="$out/k1-bench"
fi
if [[ -n $matrix ]]; then
    sha256sum "$K1_BENCH" > "$out/runner.sha256"
fi

symbol() {
    awk '/^    \.name:/ {print $2; ++count} END {if (count != 1) exit 1}' "$1"
}
"$llvm/llvm-readobj" --notes "$original" > "$out/native.notes"
native_symbol=$(symbol "$out/native.notes")
for key in "${runs[@]}"; do
    generator=${generators[$key]}
    directory=$out/$key
    mkdir -p "$directory"
    if [[ -n $matrix ]]; then
        cache=${builds[$key]}/CMakeCache.txt
        sha256sum "$cache" > "$directory/cmake-cache.sha256"
        grep -E '^(CMAKE_(CXX_COMPILER|CXX_FLAGS|BUILD_TYPE|HOME_DIRECTORY):|TL_(ENABLE_LLVM_(ORDINARY|LDS_PILOT|LTO)|LLVM_))' \
            "$cache" > "$directory/build-settings.txt"
    fi
    for name in first repeat; do
        product="$directory/$name"
        "$generator" --emit-config "$named_request" --target gfx1250 --output "$product.s"
        "$llvm/llvm-mc" -triple=amdgcn-amd-amdhsa -mcpu=gfx1250 -filetype=obj "$product.s" -o "$product.o"
        "$llvm/ld.lld" -shared --no-undefined "$product.o" -o "$product.hsaco"
    done
    for type in s o hsaco; do cmp "$directory/first.$type" "$directory/repeat.$type"; done
    mv "$directory/first.hsaco" "$directory/llvm.hsaco"
    "$llvm/llvm-readobj" --notes "$directory/llvm.hsaco" > "$directory/llvm.notes"
    sha256sum "$generator" "$directory/llvm.hsaco" > "$directory/images.sha256"
    read -r image_digest _ < <(sha256sum "$directory/llvm.hsaco")
    if (( row0 )); then
        [[ $image_digest == "${row0_images[$key]}" ]] || fail "$key does not match the verified 256x128 HSS image"
    elif [[ $precision == hhs ]]; then
        [[ $image_digest == "${hhs_images[$key]}" ]] ||
            fail "$key does not match the verified $layout HHS image"
    elif (( m_contiguous_a )); then
        [[ $image_digest == "${m_contiguous_images[$key]}" ]] ||
            fail "$key does not match the verified $layout HSS image"
    elif [[ $layout == kk ]]; then
        [[ $image_digest == "${kk_images[$key]}" ]] || fail "$key does not match the verified K/K image"
    elif (( clipped_spatial )); then
        [[ $image_digest == "${kn_clipped_images[$key]}" ]] || fail "$key does not match the verified K/N HSS image"
    else
        for digest in "${kk_images[@]}"; do
            [[ $image_digest != "$digest" ]] || fail "$key generated a K/K image for the K/N campaign"
        done
        for digest in "${hhs_images[@]}"; do
            [[ $image_digest != "$digest" ]] || fail "$key generated an HHS image for the HSS campaign"
        done
        for digest in "${m_contiguous_images[@]}"; do
            [[ $image_digest != "$digest" ]] || fail "$key generated an M-contiguous A image for the K/N campaign"
        done
        for digest in "${row0_images[@]}"; do
            [[ $image_digest != "$digest" ]] || fail "$key generated a row-0 image for the K/N row-1 campaign"
        done
    fi
    if [[ $layout == kk-row0 ]]; then
        python3 -B - "$bench_dir/.." "$out/native.notes" "$directory/llvm.notes" <<'PYTHON'
from pathlib import Path
import sys
sys.path.insert(0, sys.argv[1])
from test_k0_composition import metadata_contract

native, generated = (metadata_contract(Path(path).read_text()) for path in sys.argv[2:])
if native["version"] != 3 or generated["version"] != 3 or len(native["args"]) != 29:
    raise SystemExit("K/K row 0 requires the pinned 29-field v3 launch ABI")
if native["args"] != generated["args"]:
    raise SystemExit("K/K row 0 LLVM argument fields differ from native")
for key, expected in (("kernarg_segment_size", "144"), ("kernarg_segment_align", "8"),
                      ("max_flat_workgroup_size", "128"), ("wavefront_size", "32")):
    if native["kernel"][key] != expected or generated["kernel"][key] != expected:
        raise SystemExit(f"K/K row 0 unexpected {key}")
PYTHON
    fi
    if [[ -n $matrix ]]; then
        fixed_lds=0
        case ${key%/*} in
            b-only) fixed_lds=2048 ;;
            a-plus-b) fixed_lds=4096 ;;
            tensor-b-step) fixed_lds=2048 ;;
            tensor-b-depth) fixed_lds=16384 ;;
            kn-row0-tensor-ab-depth-loop|kn-row0-tensor-vector-output|*-row0-tensor-clipped-spatial*) fixed_lds=98304 ;;
            tensor-ab-depth|tensor-ab-depth-loop|*-tensor-ab-depth-loop|*-hhs-tensor-ab-depth-loop-clipped-*|*tensor-ab-depth-loop-clipped-spatial) fixed_lds=32768 ;;
            tensor-ab-depth-overlap|kk-tensor-ab-depth-overlap) fixed_lds=65536 ;;
        esac
        grep -Eq "^[[:space:]]*\\.group_segment_fixed_size:[[:space:]]+$fixed_lds$" "$directory/llvm.notes" ||
            fail "$key generated an unexpected fixed LDS size"
        if [[ $key == direct/* ]]; then
            grep -Eq '^[[:space:]]*global_load_tr16_b128[[:space:]]' "$directory/first.s" ||
                fail "$key generated without the direct B transposing load"
        fi
        if [[ $key == kn-row0-tensor-vector-output/* || $key == *-row0-tensor-clipped-spatial-vector-output/* ]]; then
            grep -Eq '^[[:space:]]*global_load_b128[[:space:]]' "$directory/first.s" &&
                grep -Eq '^[[:space:]]*global_store_b128[[:space:]]' "$directory/first.s" ||
                fail "$key generated without the expected 128-bit C/D output"
        fi
        if [[ $key == tensor-*/* || $key == *-tensor-*/* ]]; then
            copies=$(grep -Ec '^[[:space:]]*tensor_load_to_lds[[:space:]]' "$directory/first.s" || true)
            waits=$(grep -Ec '^[[:space:]]*s_wait_tensorcnt[[:space:]]' "$directory/first.s" || true)
            expected_copies=1
            case $key in tensor-ab-depth/*|tensor-ab-depth-loop/*|tensor-ab-depth-loop-clipped-spatial/*|tensor-ab-depth-overlap/*|*-tensor-*/*) expected_copies=2 ;; esac
            (( waits > 0 && copies == waits * expected_copies )) ||
                fail "$key generated without the expected Tensor DMA copies and waits"
        fi
    fi
done

verify_rows() {
    awk -F '\t' -v phase="$2" -v throughput="$throughput" -v layout="$layout" -v precision="$precision" \
        -v mixed_epilogue="$check_mixed_epilogue" -v row0_vector_output="$row0_vector_output" -v row0_spatial="$row0_clipped_spatial" -v clipped_k="$clipped_k" -v clipped_spatial="$clipped_spatial" '
        $1 == phase {
            if (NF != 7 ||
                $3 !~ /^(packed|external)$/ || $4 !~ /^(native|llvm)$/ || seen[$2,$3,$4]++)
                bad=1
            if (layout == "kk-row0") {
                if ($5 != 1) bad=1
                if ($2 ~ /^kk-(inline|device)-(full|zero)$/ || $2 ~ /^kk-device-(odd-a|k129|k257)$/) {
                    if ($6 != 1 || $7 != 32768) bad=1
                } else if ($2 ~ /^kk-(inline|device)-m-edge$/) {
                    if ($6 != 2 || $7 != 32896) bad=1
                } else if ($2 ~ /^kk-(inline|device)-n-edge$/) {
                    if ($6 != 2 || $7 != 33024) bad=1
                } else bad=1
            } else if (layout == "mn-row0" || layout == "mk-row0") {
                prefix = substr(layout,1,2)
                if ($2 == prefix "-full-cd") { if ($5 != 1 || $6 != 1 || $7 != 32768) bad=1 }
                else if ($2 == prefix "-aligned-m-edge-cd" || $2 == prefix "-odd-a") {
                    if ($5 != 1 || $6 != 2 || $7 != 32896) bad=1
                } else if (layout == "mk-row0" && $2 == "mk-aligned-n-edge-cd") {
                    if ($5 != 1 || $6 != 2 || $7 != 33024) bad=1
                } else bad=1
            } else if (layout == "kn-row0") {
                if ($2 == "row0-edge") { if ($5 != 1 || $6 != 4 || $7 != 33153) bad=1 }
                else if (row0_spatial) {
                    if ($2 == "row0-full-cd") { if ($5 != 1 || $6 != 1 || $7 != 32768) bad=1 }
                    else if ($2 == "row0-aligned-n-edge-cd" || $2 == "row0-odd-cd") {
                        if ($5 != 1 || $6 != 2 || $7 != 33024) bad=1
                    } else bad=1
                } else if ($2 == "row0-aligned") { if ($5 != 2 || $6 != 3 || $7 != 98304) bad=1 }
                else if ($2 == "row0-mixed" && !row0_vector_output) { if ($5 != 3 || $6 != 6 || $7 != 98689) bad=1 }
                else if ($2 == "row0-aligned-cd" && row0_vector_output) { if ($5 != 2 || $6 != 3 || $7 != 98304) bad=1 }
                else if ($2 == "row0-mixed-cd" && row0_vector_output) { if ($5 != 3 || $6 != 6 || $7 != 98689) bad=1 }
                else if ($2 == "row0-no-c" && row0_vector_output) { if ($5 != 1 || $6 != 1 || $7 != 32768) bad=1 }
                else bad=1
            } else if ($2 == "mixed-epilogue") {
                if (!mixed_epilogue || $5 != 3 || $6 != 4 || $7 != 3846)
                    bad=1
            } else if (throughput) {
                if ($2 != "throughput-k1024-192-wg" || $5 != 2 || $6 != 192 || $7 != 196608)
                    bad=1
            } else if ($2 == "device-alpha-edge") {
                if (!clipped_spatial || layout != "kk" || precision != "hss" || $5 != 2 || $6 != 5 || $7 != 2113)
                    bad=1
            } else if ($2 == "device-alpha-k256") {
                if (clipped_spatial || layout != "kk" || precision != "hss" || $5 != 2 || $6 != 2 || $7 != 2048)
                    bad=1
            } else if (clipped_spatial) {
                if ($2 == "spatial-n-edge") { if ($5 != 1 || $6 != 4 || $7 != 2112) bad=1 }
                else if ($2 == "spatial-mn-corner") { if ($5 != 1 || $6 != 4 || $7 != 1089) bad=1 }
                else if ($2 == "exact-k256") { if ($5 != 2 || $6 != 2 || $7 != 2048) bad=1 }
                else bad=1
            } else if ($2 == "aligned-tail-k257") {
                if (!clipped_k || $5 != 1 || $6 != 8 || $7 != 8192)
                    bad=1
            } else if ($2 !~ /^(exact-k256|aligned-k1024|strided-edge-k513)$/ || (clipped_k && $2 == "aligned-k1024"))
                bad=1
            ++n
        }
        END {
            expected = throughput ? (mixed_epilogue ? 8 : 4) : (mixed_epilogue || layout == "kk" ? 16 : 12)
            if (row0_vector_output || (clipped_spatial && layout == "kk" && precision == "hss")) expected = 20
            if (row0_spatial) expected = layout == "kk-row0" ? 44 : (layout == "mn-row0" ? 12 : 16)
            if (bad || n != expected) exit 1
        }
    ' "$1"
}

verify_throughput_samples() {
    LC_ALL=C awk -F '\t' -v rounds="$2" -v layout="$layout" -v row0="$row0" -v row0_vector_output="$row0_vector_output" -v row0_spatial="$row0_clipped_spatial" -v clipped_k="$clipped_k" -v clipped_spatial="$clipped_spatial" '
        $1 == "sample" {
            if (layout == "kk-row0")
                valid_fixture = $2 ~ /^kk-device-(full|[mn]-edge|odd-a)$/
            else if (layout == "mk-row0")
                valid_fixture = $2 ~ /^mk-aligned-[mn]-edge-cd$/
            else if (row0_spatial)
                valid_fixture = $2 == (layout == "mn-row0" ? "mn-aligned-m-edge-cd" : "row0-aligned-n-edge-cd")
            else if (clipped_spatial)
                valid_fixture = $2 ~ /^(spatial-n-edge|spatial-mn-corner)$/
            else if (clipped_k)
                valid_fixture = $2 ~ /^(aligned-tail-k257|strided-edge-k513)$/
            else if (row0_vector_output)
                valid_fixture = $2 ~ /^(row0-aligned-cd|row0-aligned|row0-edge)$/
            else
                valid_fixture = row0 ? $2 ~ /^(row0-aligned|row0-edge)$/ : $2 == "throughput-k1024-192-wg"
            if (NF != 7 || !valid_fixture ||
                $3 !~ /^(packed|external)$/ || $4 !~ /^(0|[1-9][0-9]*)$/ || $4 >= rounds ||
                $5 !~ /^[01]$/ || $6 != (($4+$5)%2 ? "llvm" : "native") || seen[$2,$3,$4,$5]++ ||
                $7 !~ /^([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?$/ || $7 <= 0)
                bad=1
            ++n
        }
        END {
            if (row0_spatial) expected = layout == "kk-row0" ? 16 : (layout == "mk-row0" ? 8 : 4)
            else if (row0_vector_output) expected = 12
            else expected = (row0 || clipped_k || clipped_spatial) ? 8 : 4
            if (bad || rounds < 2 || rounds % 2 || n != expected * rounds) exit 1
        }
    ' "$1"
}

summarize_throughput() {
    awk -F '\t' '$1 == "sample" { print $3, $6, $7 }' "$1" |
        LC_ALL=C sort -k1,1 -k2,2 -k3,3g |
        LC_ALL=C awk '
            function emit( middle, median) {
                if (!n) return
                middle = int(n / 2)
                median = n % 2 ? elapsed[middle+1] : (elapsed[middle] + elapsed[middle+1]) / 2
                printf "%s\t%s\t%.9g\t%.9g\n", route, arm, median, (2 * 196608 * 1024) / (1e6 * median)
            }
            BEGIN { print "route\tarm\tmedian_us\tmedian_tflops" }
            $1 != route || $2 != arm { emit(); route = $1; arm = $2; n = 0 }
            { elapsed[++n] = $3 }
            END { emit() }
        '
}

compare() {
    local key=$1 phase=$2 summary=$3 llvm_symbol
    shift 3
    llvm_symbol=$(symbol "$out/$key/llvm.notes")
    "$K1_BENCH" "$benchmark" "$phase" "$original" "$native_symbol" \
        "$out/$key/llvm.hsaco" "$llvm_symbol" "$@" > "$summary.partial"
    grep -Fqx verification_complete "$summary.partial" && verify_rows "$summary.partial" verified ||
        fail "$key has an incomplete verification receipt"
    if [[ $phase == time ]]; then
        grep -Fqx postverification_complete "$summary.partial" && verify_rows "$summary.partial" postverified ||
            fail "$key has an incomplete postverification receipt"
        if (( throughput || row0 || clipped_k || clipped_spatial )); then
            verify_throughput_samples "$summary.partial" "$((10#$2))" ||
                fail "$key has an incomplete or unbalanced throughput timing receipt"
        else
            [[ $(grep -c $'^sample\t' "$summary.partial") == $((8 * 10#$2)) ]] ||
                fail "$key has an incomplete timing receipt"
        fi
    fi
    mv "$summary.partial" "$summary"
}
for key in "${runs[@]}"; do compare "$key" verify "$out/$key/verify.tsv"; done
if [[ -n $matrix ]]; then
    printf '%s\n' "${runs[@]}" > "$out/verified-builds.txt"
fi
if [[ ${RUN_TIMING:-0} == 1 ]]; then
    rounds=${ROUNDS:-20}
    [[ $rounds =~ ^[0-9]+$ ]] || fail "ROUNDS must be an integer"
    if [[ -n $matrix ]] || (( throughput )); then
        pending=$(mktemp -d "$out/.pending-timing.XXXXXX")
        trap 'rm -rf -- "$pending"' EXIT
        timing_root="$pending"
    else
        timing_root="$out"
    fi
    for key in "${runs[@]}"; do
        mkdir -p "$timing_root/$key"
        compare "$key" time "$timing_root/$key/time.tsv" "${WARMUPS:-6}" "$rounds" "${LAUNCHES_PER_SAMPLE:-20}"
        if (( throughput )); then
            summarize_throughput "$timing_root/$key/time.tsv" > "$timing_root/$key/throughput.tsv"
        fi
    done
    if [[ -n $matrix ]] || (( throughput )); then
        mv "$pending" "$out/timing"
        trap - EXIT
    fi
fi
