// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#ifndef TL_ENABLE_LLVM_ORDINARY
#include "app/k0-compute-probe-bindings.hpp"
#include "probe.hpp"
#else
#include "llvm-ordinary.hpp"
#include "llvm-output-conversion.hpp"
#include <llvm/Config/llvm-config.h>
#endif
#include "app/control-configuration.hpp"
#include "app/k0-configuration.hpp"
#include "app/k1-configuration.hpp"
#if defined(TL_ENABLE_LLVM_ORDINARY) && defined(TL_ENABLE_LLVM_LDS_PILOT)
#include "app/k0-yaml.hpp"
#endif
#include "generation.hpp"

#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <unistd.h>

namespace {

struct output_request {
    const char* path;
    tensilelite::kernel::target processor;
};

std::optional<output_request> parse_output_arguments(int argc, char** argv) {
    using tensilelite::kernel::target;
    if (argc == 5 && std::string_view(argv[3]) == "--output" && argv[4][0] != '\0')
        return output_request{argv[4], target::gfx950};
    if (argc != 7 || std::string_view(argv[3]) != "--target" ||
        std::string_view(argv[5]) != "--output" || argv[6][0] == '\0')
        return std::nullopt;
    const std::string_view processor = argv[4];
    if (processor == "gfx950") return output_request{argv[6], target::gfx950};
    if (processor == "gfx90a") return output_request{argv[6], target::gfx90a};
    if (processor == "gfx942") return output_request{argv[6], target::gfx942};
    if (processor == "gfx1100") return output_request{argv[6], target::gfx1100};
    if (processor == "gfx1200") return output_request{argv[6], target::gfx1200};
    if (processor == "gfx1201") return output_request{argv[6], target::gfx1201};
    if (processor == "gfx1250") return output_request{argv[6], target::gfx1250};
    return std::nullopt;
}

int write_new_kernel(const std::filesystem::path& destination,std::string_view source) {
    // Publish the closed file without replacing a path created by another process.
    auto temporary=(destination.parent_path()/".tensilelite-XXXXXX").string();
    const int fd=::mkstemp(temporary.data());
    if(fd<0) {
        std::cerr<<"Unable to create an output file.\n";
        return 1;
    }
    auto* file=::fdopen(fd,"wb");
    const bool wrote=file && std::fwrite(source.data(),1,source.size(),file)==source.size();
    const int closed=file ? std::fclose(file) : ::close(fd);
    std::error_code published,removed;
    if(wrote && closed==0) std::filesystem::create_hard_link(temporary,destination,published);
    std::filesystem::remove(temporary,removed);
    if(published==std::errc::file_exists) {
        std::cerr<<"Refusing to overwrite an existing output.\n";
        return 2;
    }
    if(!wrote || closed!=0 || published) {
        std::cerr<<"Unable to write output.\n";
        return 1;
    }
    return 0;
}

int emit_kernel(const tensilelite::kernel::request& request,const std::filesystem::path& destination,
                bool verify_repeatability=false) {
    namespace kernel=tensilelite::kernel;
    const auto result=kernel::generate(request);
    const auto* assembly=std::get_if<kernel::generated>(&result);
    if(!assembly) {
        std::cerr<<std::get<kernel::diagnostic>(result).message<<'\n';
        return 1;
    }
    if(verify_repeatability) {
        for(unsigned run=1;run<3;++run) {
            const auto replay=kernel::generate(request);
            const auto* next=std::get_if<kernel::generated>(&replay);
            if(!next || next->source.name!=assembly->source.name || next->source.text!=assembly->source.text) {
                std::cerr<<"Kernel assembly changed between generations in the same process.\n";
                return 1;
            }
        }
    }
    if(destination.empty()) {
        std::cout<<assembly->source.text;
        std::cout.flush();
        return std::cout ? 0 : 1;
    }
    return write_new_kernel(destination,assembly->source.text);
}

}

int main(int argc,char** argv) {
    namespace app=tensilelite::app;
#if defined(TL_ENABLE_LLVM_ORDINARY) && LLVM_VERSION_MAJOR >= 22
    if (argc > 1 && std::string_view(argv[1]) == "--emit-converter") {
        const auto output = parse_output_arguments(argc, argv);
        const auto name = argc > 2 ? std::string_view(argv[2]) : std::string_view{};
        const auto selected = std::ranges::find(app::k0_gfx1250_static_requests, name,
                                                &app::named_static_grid_request::name);
        if (!output || output->processor != tensilelite::kernel::target::gfx1250 ||
            selected == app::k0_gfx1250_static_requests.end() ||
            selected->request.options->schedule != tensilelite::kernel::tile_schedule::stream_k_static_parallel) {
            std::cerr << "Usage: generator --emit-converter STATIC_PARALLEL_PROFILE --target gfx1250 --output PATH\n";
            return 2;
        }
        try {
            return write_new_kernel(output->path,
                tensilelite::codegen::llvm_ordinary::generate_static_parallel_converter(
                    *selected->request.options));
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
#endif
    if(argc==2 && std::string_view(argv[1])=="--emit-k0-stdout")
        return emit_kernel(app::k0_request,{});
    if(argc==2 && std::string_view(argv[1])=="--emit-k1-stdout")
        return emit_kernel(app::k1_request,{});
    if(argc==2 && std::string_view(argv[1])=="--emit-k0-16x16-stdout")
        return emit_kernel(app::k0_16x16_request,{});
#if defined(TL_ENABLE_LLVM_ORDINARY) && defined(TL_ENABLE_LLVM_LDS_PILOT)
    const auto named_config = argc > 2 ? std::string_view(argv[2]) : std::string_view{};
    if (argc > 2 && std::string_view(argv[1]) == "--emit-config" &&
        (named_config == "k1-gfx950-release-v2" || named_config == "k1-gfx950-release-v2-hhs" ||
         named_config == "k1-gfx950-release-v2-kk" || named_config == "k1-gfx950-release-v2-mn" ||
         named_config == "k1-gfx950-release-v2-hhs-kk" || named_config == "k1-gfx950-release-v2-hhs-mn" ||
         named_config == "k1-gfx950-release-v2-mk" || named_config == "k1-gfx950-release-v2-hhs-mk")) {
        const auto output = parse_output_arguments(argc, argv);
        if (!output || output->processor != tensilelite::kernel::target::gfx950) {
            std::cerr << "Usage: generator --emit-config k1-gfx950-release-v2[-hhs][-kk|-mn|-mk] --target gfx950 --output PATH\n";
            return 2;
        }
        try {
            using tensilelite::kernel::cd_format;
            using tensilelite::kernel::contiguous_axis;
            const auto cd = named_config.starts_with("k1-gfx950-release-v2-hhs")
                ? cd_format::f16 : cd_format::f32;
            tensilelite::kernel::operand_layout operands{};
            const bool m_k = named_config.ends_with("-mk");
            if (m_k || named_config.ends_with("-kk"))
                operands.b = contiguous_axis::reduction;
            if (m_k || named_config.ends_with("-mn"))
                operands.a = contiguous_axis::free;
            return write_new_kernel(output->path,
                tensilelite::codegen::llvm_ordinary::generate_gfx950_grouped_release_v2(cd, operands).source.text);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
#endif
    if(argc>1 && std::string_view(argv[1])=="--emit-config") {
        const int output_args = argc >= 4 && std::string_view(argv[3]) == "--target" ? 7 : 5;
        const auto output = argc >= output_args ? parse_output_arguments(output_args, argv) : std::nullopt;
        if (!output) {
            std::cerr<<"Usage: generator --emit-config k0|k1|k0-16x16|k0-32x64|k0-32x64-256|k0-32x64-256-mfma32|k0-64x32-256-mfma32|k0-64x64-256-mfma32 [--target gfx950|gfx90a|gfx942|gfx1100|gfx1200|gfx1201|gfx1250] --output PATH\n"
                     <<"       generator --emit-config k0 --target gfx90a|gfx942|gfx950 --output PATH --prefetch 0|1|2\n"
                     <<"       generator --emit-config k1 --target gfx1250 --output PATH --prefetch 0|1|2\n"
                     <<"       generator --emit-config k0 --target gfx1250 --output PATH --prefetch 0|1|2\n"
                     <<"       generator --emit-config k1 --target gfx1100 --output PATH --prefetch 0\n"
                     <<"       generator --emit-config k0|k1 --target gfx1200|gfx1201 --output PATH --prefetch 0\n"
                     <<"       generator --emit-config k0-160x32-sk5-static|k0-160x32-sk5-persistent|k0-160x32-sk5-tree-pair|k0-160x32-sk5-dynamic|k0-160x32-sk5-dynamic-pair|k0-160x32-sk5-split2|k0-160x32-sk5-mixed-split2|k0-160x32-sk5-split3|k0-160x32-sk5-split3-depth64|k0-160x32-sk5-split2-depth128|k0-160x32-sk5-split3-depth128 --target gfx950 --output PATH\n"
                     <<"       generator --emit-config k0-TILE-mfma-32x32x8[-hhs] --target gfx90a --output PATH (TILE 64x128 or 128x128)\n"
                     <<"       generator --emit-config k0-256x128-mfma-32x32x8-scratch[-hhs] --target gfx90a --output PATH\n"
                     <<"       generator --emit-config k0-32x16-mfma16-preshuffled-a --target gfx942 --output PATH\n"
                     <<"       generator --emit-config k0-32x16-mfma16-fp8-a|k0-32x16-mfma16-fp8-b --target gfx942 --output PATH\n"
                     <<"       generator --emit-config k0-64x16-mfma16-fp8-b --target gfx942 --output PATH\n"
                     <<"       Append -scaled to a gfx942 FP8 configuration to use the scalar-scale launch packet\n"
                     <<"       generator --emit-config k1-32x32-mfma16|k1-16x32-mfma16|k1-32x16-mfma16 --target gfx90a|gfx942|gfx950 --output PATH [--prefetch 0|1|2]\n"
                     <<"       generator --emit-config k1-32x32-mfma16-hhs --target gfx90a --output PATH\n"
                     <<"       generator --emit-config k1-TILE-mfma16-compact|k1-TILE-mfma16-hhs-compact --target gfx90a|gfx942 --output PATH\n"
                     <<"       Compact tiles use 32x32, with additional 16x16 and 32x16 tiles for gfx942.\n"
                     <<"       generator --emit-config k1-32x16-wmma32 --target gfx1250 --output PATH --prefetch 1|2\n"
                     <<"       generator --emit-config k0-16x16-depth64-wmma32 --target gfx1250 --output PATH\n"
                     <<"       generator --emit-config k0-64x32-wmma32|k0-32x64-wmma32|k0-64x64-wmma32 --target gfx1250 --output PATH --prefetch 1|2\n"
                     <<"       Optional suffix: [--operand-layout a-free|b-k|a-free-b-k] [--bias-format bf16] [--cd-format f16|bf16] [--ab-format bf16] [--depth-u 64|128]\n"
                     <<"       gfx90a K0 narrow split: --prefetch 2 --operand-layout b-k --cd-format f16|bf16 --depth-u 64 --narrow-split-workspace 2 (add --ab-format bf16 for BF16 C/D)\n"
                     <<"       gfx950 MFMA32 options: [--lds-b-padding BYTES] [--lds-tail guarded|separate]"
                       " [--lds-b-read transpose] [--lds-b-xor-shift 0|1|2|3|4] [--prefetch 0|1|2]\n"
                     <<"       gfx950 MFMA32 compact LDS: --lds-copy register128|direct128|interleaved128\n"
                     <<"       gfx942 K1 16x16 HSS: [--prefetch 0|1|2] [--lds-copy register128|register128-a|register128-b]\n"
                     <<"       gfx90a K1 32x32 HSS: --operand-layout b-k --lds-copy register128|register128-b|register128-ab\n";
            for (const auto& profile : app::k0_gfx1250_static_requests)
                std::cerr << "       generator --emit-config " << profile.name << " --target gfx1250 --output PATH\n";
            return 2;
        }
        using tensilelite::kernel::contiguous_axis;
        using tensilelite::kernel::operand_layout;
        const std::string_view config=argv[2];
        std::optional<operand_layout> layout;
        const auto processor = output->processor;
        const bool gfx90a_register128_profile =
            config == "k1-32x32-mfma16" && processor == tensilelite::kernel::target::gfx90a;
        const bool gfx942_register128_profile =
            config == "k1" && processor == tensilelite::kernel::target::gfx942;
        const bool k1_register128_profile = gfx90a_register128_profile || gfx942_register128_profile;
        std::optional<tensilelite::kernel::lds_operand_copy> k1_register128;
        bool bf16_bias = false;
        std::optional<tensilelite::kernel::cd_format> cd;
        bool bf16_ab = false;
        std::optional<unsigned> depth;
        bool narrow_split_workspace = false;
        while (argc >= output_args + 2) {
            const std::string_view option = argv[argc - 2], value = argv[argc - 1];
            if (option == "--operand-layout" && !layout) {
                if (value == "a-free")
                    layout = {contiguous_axis::free, contiguous_axis::free};
                else if (value == "b-k")
                    layout = {contiguous_axis::reduction, contiguous_axis::reduction};
                else if (value == "a-free-b-k")
                    layout = {contiguous_axis::free, contiguous_axis::reduction};
                else {
                    std::cerr << "--operand-layout requires a-free, b-k, or a-free-b-k\n";
                    return 2;
                }
            } else if (option == "--lds-copy" && !k1_register128 && k1_register128_profile &&
                       (value == "register128" || value == "register128-b" ||
                        (gfx942_register128_profile && value == "register128-a") ||
                        (gfx90a_register128_profile && value == "register128-ab"))) {
                using tensilelite::kernel::lds_operand_copy;
                if (value == "register128")
                    k1_register128 = lds_operand_copy::register_128;
                else if (value == "register128-a")
                    k1_register128 = lds_operand_copy::register_128_a;
                else if (value == "register128-b")
                    k1_register128 = lds_operand_copy::register_128_b;
                else
                    k1_register128 = lds_operand_copy::register_128_ab;
            } else if (option == "--bias-format" && value == "bf16" && !bf16_bias) {
                bf16_bias = true;
            } else if (option == "--cd-format" && !cd && (value == "f16" || value == "bf16")) {
                cd = value == "f16" ? tensilelite::kernel::cd_format::f16 : tensilelite::kernel::cd_format::bf16;
            } else if (option == "--ab-format" && value == "bf16" && !bf16_ab) {
                bf16_ab = true;
            } else if (option == "--narrow-split-workspace" && value == "2" && !narrow_split_workspace) {
                narrow_split_workspace = true;
            } else if (option == "--depth-u" && (value == "64" || value == "128") && !depth) {
                depth = value == "64" ? 64 : 128;
            } else {
                break;
            }
            argc -= 2;
        }
        const auto emit = [&](tensilelite::kernel::request request) {
            request.processor = output->processor;
            if (narrow_split_workspace)
                request.options->narrow_split_workspace = tensilelite::kernel::split_workspace_layout{
                    tensilelite::kernel::split_workspace_planes::two, tensilelite::kernel::split_workgroup_order::interleaved};
            if (k1_register128)
                request.options->operand_copy = *k1_register128;
            if (layout)
                request.options->operands = *layout;
            if (bf16_bias)
                request.options->enable_bf16_bias = true;
            if (cd)
                request.options->cd = *cd;
            if (bf16_ab)
                request.options->ab = tensilelite::kernel::ab_format::bf16;
            if (depth) {
                if (*depth == 128 && (request.processor != tensilelite::kernel::target::gfx942 ||
                                      request.id != tensilelite::kernel::configuration_id::k1)) {
                    std::cerr << "--depth-u 128 requires a supported gfx942 K1 configuration\n";
                    return 2;
                }
                request.options->depth_u = *depth;
            }
            if (app::is_k1_gfx942_full_typed(request))
                request.options->launch_layout = app::k1_full_launch_layout(request.options->cd);
            if (narrow_split_workspace)
                request.options->launch_layout = app::k0_narrow_split_layout(request.options->ab);
            return emit_kernel(request, output->path);
        };
        const auto tile_shape = [config](std::string_view suffix) -> std::optional<std::array<unsigned, 2>> {
            constexpr std::string_view prefix = "k0-";
            if (!config.starts_with(prefix) || !config.ends_with(suffix))
                return std::nullopt;
            const auto tile = config.substr(prefix.size(), config.size() - prefix.size() - suffix.size());
            const auto separator = tile.find('x');
            if (separator == std::string_view::npos)
                return std::nullopt;
            unsigned rows{}, columns{};
            const auto* split = tile.data() + separator;
            const auto* end = tile.data() + tile.size();
            const auto m = std::from_chars(tile.data(), split, rows);
            const auto n = std::from_chars(split + 1, end, columns);
            if (m.ec != std::errc{} || m.ptr != split || n.ec != std::errc{} || n.ptr != end)
                return std::nullopt;
            return std::array{rows, columns};
        };
        const auto mfma32_request = [&]() -> std::optional<tensilelite::kernel::request> {
            if (config == "k0-32x64-256-mfma32") return app::k0_32x64_256_mfma32_request;
            if (config == "k0-64x32-256-mfma32") return app::k0_64x32_256_mfma32_request;
            if (config == "k0-64x64-256-mfma32") return app::k0_64x64_256_mfma32_request;
            if (config == "k0-128x64-512-mfma32") return app::k0_128x64_512_mfma32_request;
            if (config == "k0-64x128-512-mfma32") return app::k0_64x128_512_mfma32_request;
            if (config == "k0-128x128-512-mfma32") return app::k0_128x128_512_mfma32_request;
            if (config == "k0-256x128-512-mfma32") return app::k0_256x128_512_mfma32_request;
            if (config == "k0-256x256-1024-mfma32") return app::k0_256x256_1024_mfma32_request;
            if (const auto tile = tile_shape("-256-mfma32"))
                return app::k0_origami_request((*tile)[0], (*tile)[1]);
            return std::nullopt;
        }();
        if (mfma32_request && output->processor == tensilelite::kernel::target::gfx950) {
            auto request = *mfma32_request;
            auto& options = *request.options;
            using tensilelite::kernel::global_read_prefetch;
            using tensilelite::kernel::lds_operand_copy;
            using tensilelite::kernel::lds_tail_staging;
            bool prefetch_selected = false;
            for (int index = output_args; index < argc; index += 2) {
                if (index + 1 == argc) {
                    std::cerr << "Missing value for " << argv[index] << '\n';
                    return 2;
                }
                const std::string_view option = argv[index], value = argv[index + 1];
                if (option == "--lds-b-padding" && !options.lds_b_padding_bytes) {
                    unsigned bytes{};
                    const auto end = value.data() + value.size();
                    const auto parsed = std::from_chars(value.data(), end, bytes);
                    if (parsed.ec != std::errc{} || parsed.ptr != end || !app::valid_k0_wide_mfma_lds_b_padding(bytes)) {
                        std::cerr << "--lds-b-padding requires a multiple of 8 between 0 and 96 bytes\n";
                        return 2;
                    }
                    options.lds_b_padding_bytes = bytes;
                } else if (option == "--lds-b-xor-shift" && !options.lds_b_xor_shift) {
                    if (value.size() != 1 || value.front() < '0' || value.front() > '4') {
                        std::cerr << "--lds-b-xor-shift requires an integer from 0 through 4\n";
                        return 2;
                    }
                    options.lds_b_xor_shift = static_cast<unsigned>(value.front() - '0');
                } else if (option == "--lds-tail" && options.tail_staging == lds_tail_staging::scalar) {
                    if (value != "guarded" && value != "separate") {
                        std::cerr << "--lds-tail requires guarded or separate\n";
                        return 2;
                    }
                    options.tail_staging = value == "guarded" ? lds_tail_staging::guarded : lds_tail_staging::separate;
                } else if (option == "--prefetch" && !prefetch_selected &&
                           value.size() == 1 && value.front() >= '0' && value.front() <= '2') {
                    options.prefetch_global_read = static_cast<global_read_prefetch>(value.front() - '0');
                    prefetch_selected = true;
                } else if (option == "--lds-copy" && options.operand_copy == lds_operand_copy::ordinary &&
                           (value == "register128" || value == "direct128" || value == "interleaved128")) {
                    options.operand_copy = value == "register128" ? lds_operand_copy::register_128 :
                        value == "direct128" ? lds_operand_copy::direct_128 : lds_operand_copy::interleaved_128;
                } else if (option == "--lds-b-read" && !options.transpose_lds_b && value == "transpose") {
                    options.transpose_lds_b = true;
                } else {
                    std::cerr << "Unsupported or repeated gfx950 MFMA32 option " << option << '\n';
                    return 2;
                }
            }
            return emit(request);
        }
        const auto mfma16_request = [&]() -> std::optional<tensilelite::kernel::request> {
            if (output->processor == tensilelite::kernel::target::gfx942) {
                if (const auto tile = tile_shape("-256-mfma16-depth64"))
                    return app::k0_gfx942_mfma16_request((*tile)[0], (*tile)[1], 64);
                if (const auto tile = tile_shape("-256-mfma16-depth128"))
                    return app::k0_gfx942_mfma16_request((*tile)[0], (*tile)[1], 128);
            }
            if (config == "k1-32x32-mfma16") return app::k1_32x32_mfma16_request;
            if (config == "k1-32x32-mfma16-hhs") return app::k1_gfx90a_hhs_request;
            if (output->processor == tensilelite::kernel::target::gfx90a)
                for (const auto& profile : app::k1_gfx90a_grouped_requests)
                    if (config == profile.name) return profile.request;
            if (output->processor == tensilelite::kernel::target::gfx942) {
                for (const auto& profile : app::k1_gfx942_bbs_requests)
                    if (config == profile.name) return profile.request;
                if (config == app::k1_gfx942_register128_rotate_request.name)
                    return app::k1_gfx942_register128_rotate_request.request;
                for (const auto* profile : app::k1_gfx942_scaled_fp8_requests)
                    if (config == profile->name) return profile->request;
                for (const auto& profile : app::k1_gfx942_typed_requests)
                    if (config == profile.name) return profile.request;
                for (const auto& profile : app::k1_gfx942_full_rectangular_requests)
                    if (config == profile.name) return profile.request;
                for (const auto& profile : app::k1_gfx942_compact_requests)
                    if (config == profile.name) return profile.request;
            }
            if (config == "k1-32x32-mfma16-compact") return app::k1_gfx90a_hss_compact_request;
            if (config == "k1-32x32-mfma16-hhs-compact") return app::k1_gfx90a_hhs_compact_request;
            if (config == "k1-16x32-mfma16") return app::k1_16x32_mfma16_request;
            if (config == "k1-32x16-mfma16") return app::k1_32x16_mfma16_request;
            return std::nullopt;
        }();
        const auto wmma_request = [&]() -> std::optional<tensilelite::kernel::request> {
            if (config == "k0-16x16-depth64-wmma32") return app::k0_16x16_depth64_wmma32_request;
            if (config == "k0-16x16-depth64-wmma32-kk-device-alpha") return app::k0_16x16_kk_device_alpha_request;
            if (config == "k0-256x128-depth64-wmma32")
                return app::k0_gfx1250_ordinary_256x128_request;
            if (config == "k0-256x128-depth64-wmma32-tensor-dma")
                return app::k0_gfx1250_ordinary_256x128_dma_request;
            if (config == "k0-256x128-depth64-wmma32-mn")
                return app::k0_gfx1250_ordinary_256x128_mn_request;
            if (config == "k0-256x128-depth64-wmma32-mn-tensor-dma")
                return app::k0_gfx1250_ordinary_256x128_mn_dma_request;
            if (config == "k0-256x128-depth64-wmma32-mk")
                return app::k0_gfx1250_ordinary_256x128_mk_request;
            if (config == "k0-256x128-depth64-wmma32-kk-device-alpha")
                return app::k0_gfx1250_ordinary_256x128_kk_request;
            if (config == "k0-64x32-wmma32") return app::k0_64x32_wmma32_request;
            if (config == "k0-32x64-wmma32") return app::k0_32x64_wmma32_request;
            if (config == "k0-64x64-wmma32") return app::k0_64x64_wmma32_request;
            if (config == "k1-32x16-wmma32") return app::k1_32x16_wmma32_request;
            if (config == "k1-16x32-wmma32") return app::k1_16x32_wmma32_request;
            if (config == "k1-32x32-wmma32") return app::k1_32x32_wmma32_request;
            if (output->processor == tensilelite::kernel::target::gfx1250) {
                for (const auto& profile : app::k1_gfx1250_grid_requests)
                    if (config == profile.name) return profile.request;
            }
            return std::nullopt;
        }();
        const bool has_prefetch = argc == output_args + 2 && std::string_view(argv[output_args]) == "--prefetch";
        if (has_prefetch) {
            using tensilelite::kernel::global_read_prefetch;
            const auto processor = output->processor;
            using tensilelite::kernel::target;
            const bool k0 = config == "k0";
            const bool k1 = config == "k1";
            const bool cdna = processor == target::gfx90a || processor == target::gfx942 || processor == target::gfx950;
            const bool rdna4_wmma16 = processor == target::gfx1200 || processor == target::gfx1201;
            const bool supported = (cdna && (k0 || mfma16_request)) || (processor == target::gfx1100 && k1)
                || (processor == target::gfx942 && k1) || (rdna4_wmma16 && (k0 || k1))
                || (processor == target::gfx1250 && (k0 || k1 || wmma_request.has_value()));
            if (!supported) {
                std::cerr << "--prefetch with --emit-config is unavailable for this kernel and target\n";
                return 2;
            }
            auto request = wmma_request.value_or(mfma16_request.value_or(k0 ? app::k0_request : app::k1_request));
            const std::string_view value = argv[argc - 1];
            if (value.size() != 1 || value[0] < '0' || value[0] > '2') {
                std::cerr << (request.id == tensilelite::kernel::configuration_id::k1 ? "K1" : "K0")
                          << " --prefetch must be 0, 1, or 2\n";
                return 2;
            }
            request.options->prefetch_global_read = static_cast<global_read_prefetch>(value[0] - '0');
            return emit(request);
        }
        if (argc != output_args) {
            std::cerr << "Unsupported option " << argv[output_args] << " for " << config << '\n';
            return 2;
        }
        if(config=="k0") return emit(app::k0_request);
        if(config=="k0-160x32-sk5-static") return emit(app::k0_stream_k_whole_tiles_request);
        if(config=="k0-160x32-sk5-persistent") return emit(app::k0_stream_k_persistent_request);
        if(config=="k0-160x32-sk5-tree-pair") return emit(app::k0_stream_k_tree_pair_request);
        const auto static_profile = std::ranges::find(app::k0_gfx1250_static_requests, config,
                                                      &app::named_static_grid_request::name);
        if (static_profile != app::k0_gfx1250_static_requests.end())
            return emit(static_profile->request);
        const auto stream_k_n32 = std::ranges::find(app::k0_stream_k_n32_requests, config,
                                                   &app::stream_k_n32_request::name);
        if (stream_k_n32 != app::k0_stream_k_n32_requests.end())
            return emit(stream_k_n32->request);
        if(config=="k0-160x32-sk5-dynamic") return emit(app::k0_stream_k_dynamic_request);
        if(config=="k0-160x32-sk5-dynamic-pair") return emit(app::k0_stream_k_dynamic_pair_request);
        if(config=="k0-160x32-sk5-split2") return emit(app::k0_stream_k_dynamic_split2_request);
        if(config=="k0-160x32-sk5-mixed-split2") return emit(app::k0_stream_k_dynamic_mixed_request);
        if(config=="k0-160x32-sk5-split3") return emit(app::k0_stream_k_dynamic_split3_request);
        if(config=="k0-160x32-sk5-split3-depth64") return emit(app::k0_stream_k_dynamic_split3_depth64_request);
        if(config=="k0-160x32-sk5-split2-depth128") return emit(app::k0_stream_k_dynamic_split2_depth128_request);
        if(config=="k0-160x32-sk5-split3-depth128") return emit(app::k0_stream_k_dynamic_split3_depth128_request);
        if(config=="k0-160x32-sk5-split4-depth128") return emit(app::k0_stream_k_dynamic_split4_depth128_request);
        if(config=="k0-160x32-sk5-split4-depth128-b-k") return emit(app::k0_stream_k_split4_b_k_request);
        if(config=="k0-160x32-sk5-split4-depth128-a-free-b-k")
            return emit(app::k0_stream_k_split4_a_free_b_k_request);
        if(config=="k0-160x32-sk5-split4-depth128-bf16") return emit(app::k0_stream_k_split4_bf16_request);
        const auto stream_k_bbs = std::ranges::find(app::k0_stream_k_bbs_requests, config,
                                                   &app::named_stream_k_request::name);
        if (stream_k_bbs != app::k0_stream_k_bbs_requests.end())
            return emit(stream_k_bbs->request);
        const auto stream_k_n64 = std::ranges::find(app::k0_stream_k_n64_requests, config,
                                                   &app::named_stream_k_request::name);
        if (stream_k_n64 != app::k0_stream_k_n64_requests.end())
            return emit(stream_k_n64->request);
        if(config=="k0-64x32-sk5-split4-depth128-bf16") return emit(app::k0_stream_k_split4_64x32_bf16_request);
        if(config=="k0-128x32-sk5-split4-depth128-bf16") return emit(app::k0_stream_k_split4_128x32_bf16_request);
        if(config=="k0-128x32-sk5-split4-depth128-bf16-workspace-quad")
            return emit(app::k0_stream_k_split4_128x32_bf16_quad_workspace_request);
        if(config=="k0-160x32-sk5-split4-depth128-hhs") return emit(app::k0_stream_k_split4_hhs_request);
        if(config=="k0-64x32-sk5-split4-depth128-hhs") return emit(app::k0_stream_k_split4_64x32_hhs_request);
        if(config=="k0-128x32-sk5-split4-depth128-hhs") return emit(app::k0_stream_k_split4_128x32_hhs_request);
        if(config=="k0-128x32-sk5-split4-depth128-hhs-workspace-vector")
            return emit(app::k0_stream_k_split4_128x32_hhs_vector_workspace_request);
        if(config=="k0-128x32-sk5-split4-depth128-hhs-workspace-quad")
            return emit(app::k0_stream_k_split4_128x32_hhs_quad_workspace_request);
        if(config=="k0-128x32-sk5-split4-depth128-hhs-wide128-workspace-quad")
            return emit(app::k0_stream_k_split4_128x32_hhs_wide128_quad_workspace_request);
        if(config=="k0-32x32-sk5-split4-depth128-hhs-kn") return emit(app::k0_stream_k_split4_32x32_hhs_request);
        if(config=="k0-32x64-sk5-split4-depth128-hhs-kn") return emit(app::k0_stream_k_split4_32x64_hhs_request);
        if(config=="k0-96x32-sk5-split4-depth128") return emit(app::k0_stream_k_split4_96x32_request);
        if(config=="k0-32x32-sk5-split4-depth128") return emit(app::k0_stream_k_split4_32x32_request);
        if(config=="k0-128x32-sk5-split4-depth128") return emit(app::k0_stream_k_split4_128x32_request);
        if(config=="k0-64x32-sk5-split4-depth128") return emit(app::k0_stream_k_split4_64x32_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128") return emit(app::k0_stream_k_split4_wide128_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-panel64")
            return emit(app::k0_stream_k_split4_wide128_panel64_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi")
            return emit(app::k0_stream_k_split4_wide128_panel64_fragment_phi_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose")
            return emit(app::k0_stream_k_split4_wide128_panel64_fragment_phi_transpose_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b")
            return emit(app::k0_stream_k_split4_bounded_global_b_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b-pad-a32")
            return emit(app::k0_stream_k_split4_pad_lds_a32_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr1")
            return emit(app::k0_stream_k_split4_pad_lds_a32_pgr1_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr2-rotate")
            return emit(app::k0_stream_k_split4_pad_lds_a32_pgr2_rotate_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr2-rotate-bounded-a")
            return emit(app::k0_stream_k_split4_bounded_global_a_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-panel64-fragment-phi-transpose-global-b-pad-a32-pgr2-rotate-bounded-a-lds-a-offsets")
            return emit(app::k0_stream_k_split4_lds_a_offsets_request);
        if(config=="k0-160x32-sk5-split4-depth128-prefetch2") return emit(app::k0_stream_k_split4_prefetch2_request);
        if(config=="k0-160x32-sk5-split4-depth128-wide128-prefetch2") return emit(app::k0_stream_k_split4_wide128_prefetch2_request);
        for (const auto cd_format : {tensilelite::kernel::cd_format::f32, tensilelite::kernel::cd_format::f16}) {
            const auto suffix = cd_format == tensilelite::kernel::cd_format::f32
                ? "-mfma-32x32x8" : "-mfma-32x32x8-hhs";
            if (const auto tile = tile_shape(suffix))
                if (const auto request = app::gfx90a_mfma_32x32x8_request((*tile)[0], (*tile)[1], cd_format))
                    return emit(*request);
        }
        if (config == "k0-256x128-mfma-32x32x8-scratch" ||
            config == "k0-256x128-mfma-32x32x8-scratch-hhs") {
            const auto cd = config.ends_with("-hhs") ? tensilelite::kernel::cd_format::f16
                                                     : tensilelite::kernel::cd_format::f32;
            if (const auto request = app::gfx90a_mfma_32x32x8_request(256, 128, cd, true))
                return emit(*request);
        }
        if(config=="k0-32x16-mfma16-fp8-a") return emit(app::k0_fp8_a_request);
        if(config=="k0-32x16-mfma16-fp8-b") return emit(app::k0_fp8_b_request);
        if(config=="k0-32x16-mfma16-fp8-a-scaled") return emit(app::k0_scaled_fp8_a_request);
        if(config=="k0-32x16-mfma16-fp8-b-scaled") return emit(app::k0_scaled_fp8_b_request);
        if(config=="k0-64x16-mfma16-fp8-b") return emit(app::k0_fp8_64x16_b_request);
        if(config=="k0-64x16-mfma16-fp8-b-scaled") return emit(app::k0_scaled_fp8_64x16_b_request);
        if(config=="k0-32x16-mfma16-preshuffled-a") return emit(app::k0_preshuffled_request);
        if(mfma16_request) return emit(*mfma16_request);
        if(wmma_request) return emit(*wmma_request);
        if(config=="k1") return emit(app::k1_request);
        if(config=="k0-16x16") return emit(app::k0_16x16_request);
        if(config=="k0-32x64") return emit(app::k0_32x64_request);
        if(config=="k0-32x64-256") return emit(app::k0_32x64_256_request);
        if(mfma32_request) return emit(*mfma32_request);
        std::cerr<<"Unsupported configuration: "<<argv[2]<<'\n';
        return 2;
    }
#ifdef TL_ENABLE_LLVM_ORDINARY
#ifdef TL_ENABLE_LLVM_LDS_PILOT
    const auto yaml_mode = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
    using app::k0_yaml_output;
    const auto stream_k_output = [](std::string_view value) -> std::optional<k0_yaml_output> {
        if (value == "2") return k0_yaml_output::stream_k_two;
        if (value == "3") return k0_yaml_output::stream_k_three;
        if (value == "4") return k0_yaml_output::stream_k_four;
        return std::nullopt;
    };
    const auto split_workspace_output = [](std::string_view value) -> std::optional<k0_yaml_output> {
        if (value == "2") return k0_yaml_output::narrow_split_workspace;
        if (value == "4") return k0_yaml_output::narrow_split_workspace_four;
        return std::nullopt;
    };
    const auto static_grid_output = [](std::string_view value) -> std::optional<k0_yaml_output> {
        if (value == "85") return k0_yaml_output::gfx1250_static_grid85;
        if (value == "128") return k0_yaml_output::gfx1250_static_grid128;
        if (value == "256") return k0_yaml_output::gfx1250_static_grid256;
        return std::nullopt;
    };
    if (yaml_mode == "--inspect-k0-yaml" || yaml_mode == "--inspect-k1-yaml") {
        const bool grouped = yaml_mode == "--inspect-k1-yaml";
        const auto narrow_split = !grouped && argc == 5 && std::string_view(argv[3]) == "--narrow-split-workspace"
            ? split_workspace_output(argv[4]) : std::nullopt;
        const auto stream_k = !grouped && argc == 5 && std::string_view(argv[3]) == "--stream-k-parts"
            ? stream_k_output(argv[4]) : std::nullopt;
        const auto static_grid = !grouped && argc == 5 && std::string_view(argv[3]) == "--static-grid"
            ? static_grid_output(argv[4]) : std::nullopt;
        if (argc != 3 && !narrow_split && !stream_k && !static_grid) {
            std::cerr << "Usage: generator-llvm-ordinary " << yaml_mode << " INPUT"
                      << (grouped ? "" : " [--narrow-split-workspace 2|4 | --stream-k-parts 2|3|4 | --static-grid 85|128|256]") << '\n';
            return 2;
        }
        try {
            const auto output = static_grid.value_or(stream_k.value_or(narrow_split.value_or(k0_yaml_output::ordinary)));
            std::cout << (grouped ? app::inspect_k1_yaml(argv[2]) : app::inspect_k0_yaml(argv[2], output));
            return std::cout ? 0 : 1;
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
    if (yaml_mode == "--emit-k0-yaml" || yaml_mode == "--emit-k1-yaml") {
        const bool grouped = yaml_mode == "--emit-k1-yaml";
        std::optional<unsigned> solution_index;
        std::optional<std::string_view> launch_abi;
        std::optional<k0_yaml_output> stream_k;
        std::optional<k0_yaml_output> narrow_split;
        std::optional<k0_yaml_output> static_grid;
        std::string_view tuning_option, tuning_value;
        int output_argc = argc;
        while (output_argc >= 7) {
            const std::string_view option = argv[output_argc - 2], value = argv[output_argc - 1];
            if (option == "--solution-index" && !solution_index) {
                unsigned index{};
                const auto end = value.data() + value.size();
                const auto parsed = std::from_chars(value.data(), end, index);
                if (parsed.ec != std::errc{} || parsed.ptr != end) {
                    std::cerr << "Expected an unsigned integer for --solution-index.\n";
                    return 2;
                }
                solution_index = index;
            } else if (option == "--launch-abi" && !launch_abi) {
                launch_abi = value;
            } else if (!grouped && option == "--narrow-split-workspace" && !narrow_split) {
                narrow_split = split_workspace_output(value);
                if (!narrow_split) {
                    std::cerr << "K0 YAML --narrow-split-workspace must be 2 or 4.\n";
                    return 2;
                }
            } else if (!grouped && option == "--stream-k-parts" && !stream_k) {
                stream_k = stream_k_output(value);
                if (!stream_k) {
                    std::cerr << "K0 YAML --stream-k-parts must be 2, 3 or 4.\n";
                    return 2;
                }
            } else if (!grouped && option == "--static-grid" && !static_grid) {
                static_grid = static_grid_output(value);
                if (!static_grid) {
                    std::cerr << "gfx1250 --static-grid must be 85, 128 or 256.\n";
                    return 2;
                }
            } else if (!grouped && tuning_option.empty() &&
                       (option == "--scheduler" || option == "--lds-copy" || option == "--lds-tail")) {
                tuning_option = option;
                tuning_value = value;
            } else {
                break;
            }
            output_argc -= 2;
        }
        const auto output = parse_output_arguments(output_argc, argv);
        if (!output) {
            if (grouped)
                std::cerr << "Usage: generator-llvm-ordinary --emit-k1-yaml INPUT [--target gfx90a|gfx942|gfx1250]"
                             " --output PATH --launch-abi standalone-v3|standalone-v3-104 [--solution-index INDEX]\n";
            else
                std::cerr << "Usage: generator-llvm-ordinary --emit-k0-yaml INPUT [--target gfx950|gfx90a|gfx942|gfx1100|gfx1200|gfx1201|gfx1250]"
                         " --output PATH [--solution-index INDEX] [--scheduler default|max-ilp|iterative-minreg | --lds-copy register32|direct32"
                         " | --lds-tail separate] [--narrow-split-workspace 2|4 | --stream-k-parts 2|3|4]\n"
                         "       gfx950 Stream-K requires an explicit solution index and part count.\n"
                         "       gfx1250 StaticGrid requires --launch-abi standalone-v3-216. Use --solution-index 30 for\n"
                         "       --static-grid 256 or --solution-index 39 for --static-grid 85|128.\n"
                         "       gfx942 FP8 requires --launch-abi standalone-v3-136 (unscaled)"
                         " or standalone-v3-192 (scalar A/B scales).\n"
                         "       gfx90a MFMA 32x32x8 requires --launch-abi standalone-v3-136.\n"
                         "       Compact gfx942 split workspace requires --launch-abi standalone-v3-136.\n"
                         "       Four-plane gfx942 split workspace requires an explicit solution index and launch ABI.\n"
                         "       gfx942 64x32 DepthU128 requires --launch-abi standalone-v3-176.\n";
            return 2;
        }
        const bool override_target = std::string_view(argv[3]) == "--target";
        if (grouped && launch_abi != app::k1_yaml_launch_abi && launch_abi != app::k1_compact_yaml_launch_abi) {
            std::cerr << "K1 YAML emission requires --launch-abi standalone-v3 or standalone-v3-104.\n";
            return 2;
        }
        if (grouped && override_target &&
            output->processor != tensilelite::kernel::target::gfx90a &&
            output->processor != tensilelite::kernel::target::gfx942 &&
            output->processor != tensilelite::kernel::target::gfx1250) {
            std::cerr << "K1 YAML emission requires output target gfx90a, gfx942 or gfx1250.\n";
            return 2;
        }
        if (narrow_split && (!tuning_option.empty() ||
            (override_target && output->processor != tensilelite::kernel::target::gfx90a &&
             output->processor != tensilelite::kernel::target::gfx942))) {
            std::cerr << "K0 YAML narrow split workspace requires gfx90a or gfx942 without tuning overrides.\n";
            return 2;
        }
        if (stream_k && (!solution_index || narrow_split || launch_abi || !tuning_option.empty() ||
                         (override_target && output->processor != tensilelite::kernel::target::gfx950))) {
            std::cerr << "Stream-K YAML requires an explicit solution index, target gfx950 and no other overrides.\n";
            return 2;
        }
        const bool four_planes = narrow_split == k0_yaml_output::narrow_split_workspace_four;
        if (four_planes && (!solution_index || !launch_abi ||
            (override_target && output->processor != tensilelite::kernel::target::gfx942))) {
            std::cerr << "Four-plane split workspace requires a gfx942 source, explicit solution index and launch ABI.\n";
            return 2;
        }
        using app::k0_yaml_launch_abi;
        auto catalog_abi = k0_yaml_launch_abi::ordinary;
        if (static_grid && (!solution_index || narrow_split || stream_k || !tuning_option.empty() ||
            launch_abi != app::k0_yaml_abi_name(k0_yaml_launch_abi::v3_216) ||
            (override_target && output->processor != tensilelite::kernel::target::gfx1250))) {
            std::cerr << "gfx1250 StaticGrid YAML requires an explicit solution index, standalone-v3-216 and no other overrides.\n";
            return 2;
        }
        if (!grouped && launch_abi) {
            if (launch_abi == app::k0_yaml_abi_name(k0_yaml_launch_abi::v3_136))
                catalog_abi = k0_yaml_launch_abi::v3_136;
            else if (launch_abi == app::k0_yaml_abi_name(k0_yaml_launch_abi::v3_176))
                catalog_abi = k0_yaml_launch_abi::v3_176;
            else if (launch_abi == app::k0_yaml_abi_name(k0_yaml_launch_abi::v3_192))
                catalog_abi = k0_yaml_launch_abi::v3_192;
            else if (static_grid)
                catalog_abi = k0_yaml_launch_abi::v3_216;
            else {
                std::cerr << "K0 launch ABI must be standalone-v3-136, standalone-v3-176 or standalone-v3-192.\n";
                return 2;
            }
            const bool split_abi = catalog_abi == k0_yaml_launch_abi::v3_136 ||
                (four_planes && catalog_abi == k0_yaml_launch_abi::v3_176);
            if ((narrow_split && !split_abi) || !tuning_option.empty()) {
                if (four_planes)
                    std::cerr << "Four-plane split workspace requires standalone-v3-136 or standalone-v3-176.\n";
                else
                    std::cerr << "K0 explicit launch ABI excludes tuning overrides and requires "
                                 "standalone-v3-136 with split-workspace.\n";
                return 2;
            }
        }
        try {
            using tensilelite::kernel::llvm_scheduler;
            const auto index = solution_index.value_or(0);
            const auto mode = static_grid.value_or(stream_k.value_or(narrow_split.value_or(k0_yaml_output::ordinary)));
            auto request = grouped ? app::load_k1_yaml(argv[2], solution_index, *launch_abi) : app::load_k0_yaml(argv[2], index, mode, catalog_abi);
            if (grouped && override_target && request.processor != output->processor)
                throw std::invalid_argument("K1 catalog output target must match ArchitectureName");
            if (!grouped && (launch_abi || narrow_split) && override_target && request.processor != output->processor)
                throw std::invalid_argument("Catalog launch ABI requires an output target matching ArchitectureName");
            if (override_target)
                request.processor = output->processor;
            if (tuning_option == "--lds-tail") {
                if (tuning_value != "separate")
                    throw std::invalid_argument("expected --lds-tail separate");
                request.options->tail_staging = tensilelite::kernel::lds_tail_staging::separate;
            }
            if (tuning_option == "--lds-copy") {
                using tensilelite::kernel::lds_operand_copy;
                if (tuning_value == "register32")
                    request.options->operand_copy = lds_operand_copy::register_32;
                else if (tuning_value == "direct32")
                    request.options->operand_copy = lds_operand_copy::direct_32;
                else
                    throw std::invalid_argument("expected --lds-copy register32 or direct32");
            }
            if (tuning_option == "--scheduler") {
                if (tuning_value == "max-ilp") request.scheduler = llvm_scheduler::max_ilp;
                else if (tuning_value == "iterative-minreg") request.scheduler = llvm_scheduler::iterative_minreg;
                else if (tuning_value != "default") {
                    std::cerr << "Unknown LLVM scheduler: " << tuning_value << '\n';
                    return 2;
                }
            }
            return emit_kernel(request, output->path);
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
#endif
    if(argc==3 && std::string_view(argv[1])=="--verify-k0-repeatability")
        return emit_kernel(app::k0_request,argv[2],true);
    if(argc==3 && std::string_view(argv[1])=="--verify-k1-repeatability")
        return emit_kernel(app::k1_request,argv[2],true);
    if(argc==3 && std::string_view(argv[1])=="--emit-k0")
        return emit_kernel(app::k0_request,argv[2]);
    std::cerr<<"Usage: generator-llvm-ordinary --emit-config k0|k1|k0-16x16 --output PATH\n";
#ifdef TL_ENABLE_LLVM_LDS_PILOT
    std::cerr<<"       generator-llvm-ordinary --emit-k0-yaml INPUT --output PATH [--solution-index INDEX]\n";
    std::cerr<<"       generator-llvm-ordinary --inspect-k0-yaml INPUT [--stream-k-parts 2|3|4 | --static-grid 85|128|256]\n";
    std::cerr<<"       gfx942 FP8 K0 YAML requires --launch-abi standalone-v3-136 or standalone-v3-192\n";
    std::cerr<<"       generator-llvm-ordinary --emit-k1-yaml INPUT --output PATH --launch-abi standalone-v3 [--solution-index INDEX]\n";
    std::cerr<<"       generator-llvm-ordinary --inspect-k1-yaml INPUT\n";
#endif
    return 2;
#else
    namespace codegen=tensilelite::codegen;
    const auto& layout=tensilelite::app::k0_launch_argument_layout;
    const auto option=argc==3?std::string_view(argv[1]):std::string_view{};
    const bool batched=option=="--emit-batched-compute-probe";
    const bool check_k0=option=="--verify-k0-repeatability";
    const bool full_k0=option=="--emit-k0" || check_k0;
    if(!full_k0 && !batched && option!="--emit-compute-probe") {
        std::cerr<<"Usage: generator --emit-k0 PATH or --emit-config k0|k1|k0-16x16 --output PATH\n"
                 <<"Developer probes: --emit-compute-probe PATH or --emit-batched-compute-probe PATH\n";
        return 2;
    }
    if(std::filesystem::exists(argv[2])) {
        std::cerr<<"Refusing to overwrite an existing output.\n"; return 2;
    }
    if(full_k0) return emit_kernel(app::k0_request,argv[2],check_k0);
    const auto mode=batched?codegen::ComputeProbeMode::batched:codegen::ComputeProbeMode::compute;
    const auto probe=codegen::build_compute_probe(
        mode,tensilelite::app::k0_compute_probe_argument_slots,
        codegen::reference_probe_register_pins(mode),codegen::WavefrontSize::wave64);
    std::ofstream destination(argv[2]);
    codegen::declarations(destination,probe.symbol,probe.body,layout,probe.usage);
    if(!destination) { std::cerr<<"Unable to write output.\n"; return 1; }
#endif
}
