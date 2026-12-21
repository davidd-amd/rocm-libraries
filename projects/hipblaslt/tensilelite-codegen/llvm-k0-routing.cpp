// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

#include "llvm-k0-routing.hpp"
#include "app/k1-grouped.hpp"
#include "app/k0-launch-fields.hpp"
#include "gsu-encoding.hpp"

namespace tensilelite::codegen::llvm_ordinary {
namespace {

constexpr unsigned group_count_mask = (1u << launch_route_shift) - 1;
constexpr unsigned launch_header_bytes = 16;
constexpr std::size_t launch_header_fields = 4;
constexpr unsigned grouped_alignment = 4;
constexpr unsigned batch_offset_alignment = 4;
enum class batch_field : std::size_t { d, c, a, b };

llvm::BasicBlock* block(ir_builder& ir, llvm::BasicBlock* done, llvm::StringRef name) {
    return llvm::BasicBlock::Create(ir.getContext(), name, done->getParent(), done);
}

llvm::Value* read_field(ir_builder& ir, llvm::Value* base, llvm::Type* type,
                        unsigned offset, unsigned alignment, llvm::StringRef name) {
    auto* address = ir.CreateGEP(ir.getInt8Ty(), base, ir.getInt32(offset));
    return ir.CreateAlignedLoad(type, address, llvm::Align(alignment), name);
}

Slot batch_slot(layout_view layout, batch_field field) {
    const auto index = static_cast<std::size_t>(field);
    const auto position = app::gemm_launch_fields.size() + index;
    const auto name = app::pointer_array_launch_fields[index].name;
    if (position >= layout.slots.size())
        throw std::invalid_argument("missing K0 batch byte offset " + std::string(name));
    const auto slot = layout.slots[position];
    if (slot.argument.name != name || slot.argument.type != Value::U64)
        throw std::invalid_argument("invalid K0 batch byte offset " + std::string(name));
    return slot;
}

template<std::size_t N>
constexpr auto packed_record_slots(const Layout<N>& fields) {
    std::array<Slot, N - launch_header_fields> slots{};
    for (std::size_t i = 0; i < slots.size(); ++i) {
        slots[i] = fields.slots[i + launch_header_fields];
        slots[i].offset -= launch_header_bytes;
    }
    return slots;
}

constexpr auto packed_slots = packed_record_slots(make_packed_launch_argument_layout(app::gemm_launch_fields));
constexpr auto packed_release_v2_slots = packed_record_slots(k1::release_v2_layout);
static_assert(packed_slots.front().offset == 0);
static_assert(packed_slots[4].offset == k0::grouped_layout.first_load_offset);
static_assert(packed_slots[16].offset == k0::grouped_layout.second_load_offset);
static_assert(packed_slots.back().offset + 4 == k0::grouped_layout.size);

constexpr auto external_record_slots(const ExternalRecordLayout& layout) {
    using field = ExternalField;
    const auto slot = [&layout](field identity) { return layout.field(identity); };
    auto renamed = [slot](field identity, std::string_view name) {
        auto result = slot(identity);
        result.argument.name = name;
        return result;
    };
    auto stride = [slot](field identity, std::string_view name, unsigned byte) {
        return Slot{{name, Value::U32}, slot(identity).offset + byte};
    };
    return std::array{
        renamed(field::m, "SizesFree0"), renamed(field::n, "SizesFree1"),
        renamed(field::batch_count, "SizesFree2"), renamed(field::k, "SizesSum0"),
        slot(field::a), slot(field::b), slot(field::c), slot(field::d),
        stride(field::strides_a, "strideA0", 0), stride(field::strides_a, "strideA1", 4),
        stride(field::strides_b, "strideB0", 0), stride(field::strides_b, "strideB1", 4),
        stride(field::strides_c, "strideC0", 0), stride(field::strides_c, "strideC1", 4),
        stride(field::strides_d, "strideD0", 0), stride(field::strides_d, "strideD1", 4),
        slot(field::alpha), slot(field::beta), slot(field::scale_alpha_vector),
        slot(field::bias), slot(field::bias_type), slot(field::stride_bias),
        slot(field::activation_type), slot(field::activation_alpha), slot(field::activation_beta)
    };
}

constexpr layout_view packed_record{
    packed_slots, k0::grouped_layout.size, k0::grouped_layout.size, grouped_alignment
};
constexpr layout_view packed_release_v2_record{
    packed_release_v2_slots, k0::grouped_layout.size, k0::grouped_layout.size, grouped_alignment
};
static_assert(packed_release_v2_slots.back().offset + 4 == k0::grouped_layout.size);
constexpr auto compact_slots = std::span(packed_slots).first(app::gemm_base_launch_fields.size() - launch_header_fields);
constexpr auto compact_stride = compact_slots.back().offset + bytes(compact_slots.back().argument.type);
static_assert(compact_stride == 88);
constexpr layout_view compact_packed_record{compact_slots, compact_stride, compact_stride, grouped_alignment};

constexpr auto scaled_fp8_a_packed_slots = packed_record_slots(k1::scaled_fp8_a_layout);
constexpr auto scaled_fp8_b_packed_slots = packed_record_slots(k1::scaled_fp8_b_layout);

constexpr layout_view scaled_fp8_packed_record(std::span<const Slot> slots) {
    const auto stride = slots.back().offset + bytes(slots.back().argument.type);
    return {slots, stride, stride, grouped_alignment};
}

static_assert(scaled_fp8_a_packed_slots[18].offset == 88 && scaled_fp8_a_packed_slots[19].offset == 96);
static_assert(scaled_fp8_packed_record(scaled_fp8_a_packed_slots).segment_bytes == 140);
static_assert(scaled_fp8_packed_record(scaled_fp8_b_packed_slots).segment_bytes == 140);

layout_view packed_layout(const launch_routes& routes, bool scalar_ab, kernel::operand_encoding a_encoding) {
    if (routes.abi == kernarg_abi::release_v2)
        return packed_release_v2_record;
    if (scalar_ab)
        return scaled_fp8_packed_record(a_encoding == kernel::operand_encoding::fp8_fnuz
            ? scaled_fp8_a_packed_slots : scaled_fp8_b_packed_slots);
    return routes.compact_grouped ? compact_packed_record : packed_record;
}

struct selection {
    llvm::Value* payload;
    llvm::Value* local_workgroup;
};

selection select_grouped_record(ir_builder& ir, const kernel::configuration& config,
                                llvm::Value* records, llvm::Value* count, llvm::Value* split,
                                llvm::Value* flat_workgroup, llvm::Value* external,
                                const launch_routes& routes, layout_view packed,
                                llvm::BasicBlock* done) {
    auto* search = block(ir, done, "route.search");
    auto* advance = block(ir, done, "route.advance");
    auto* selected = block(ir, done, "route.selected");
    auto* begin = ir.GetInsertBlock();

    // Packed records follow one dword per group. External records begin at the pointer.
    auto* start = ir.CreateSelect(external, ir.getInt32(0),
                                  ir.CreateMul(count, ir.getInt32(k0::grouped_layout.table_entry_bytes)));
    const auto packed_stride = packed.segment_bytes;
    auto* stride = ir.CreateSelect(external, ir.getInt32(routes.external.stride), ir.getInt32(packed_stride));
    auto* valid = ir.CreateAnd(ir.CreateIsNotNull(records), ir.CreateICmpNE(count, ir.getInt32(0)));
    valid = ir.CreateAnd(valid, ir.CreateICmpNE(split, ir.getInt32(0)));
    ir.CreateCondBr(valid, search, done);

    ir.SetInsertPoint(search);
    auto* index = ir.CreatePHI(ir.getInt32Ty(), 2, "route.index");
    index->addIncoming(ir.getInt32(0), begin);
    auto* local = ir.CreatePHI(ir.getInt32Ty(), 2, "route.local.workgroup");
    local->addIncoming(flat_workgroup, begin);
    auto* offset = ir.CreateAdd(start, ir.CreateMul(index, stride));
    auto* record = ir.CreateGEP(ir.getInt8Ty(), records, ir.CreateZExt(offset, ir.getInt64Ty()));
    const auto read_u32 = [&](unsigned slot, llvm::StringRef name) {
        return read_field(ir, record, ir.getInt32Ty(), slot, grouped_alignment, name);
    };
    const auto tiles = [&](llvm::Value* extent, unsigned tile) {
        if (routes.round_extents_in_64_bits) {
            // Widen before adding the tile bias so even UINT32_MAX rounds without overflow.
            auto* rounded = ir.CreateAdd(ir.CreateZExt(extent, ir.getInt64Ty()), ir.getInt64(tile - 1));
            return ir.CreateTrunc(ir.CreateUDiv(rounded, ir.getInt64(tile)), ir.getInt32Ty());
        }
        auto* divisor = ir.getInt32(tile);
        auto* extra = ir.CreateICmpNE(ir.CreateURem(extent, divisor), ir.getInt32(0));
        auto* result = ir.CreateAdd(ir.CreateUDiv(extent, divisor),
                                    ir.CreateZExt(extra, ir.getInt32Ty()));
        return result;
    };
    auto* m_tiles = tiles(read_u32(0, "route.m"), config.macro_tile[0]);
    auto* n_tiles = tiles(read_u32(4, "route.n"), config.macro_tile[1]);
    auto* batches = read_u32(8, "route.batches");
    auto* count_this = ir.CreateMul(ir.CreateMul(m_tiles, n_tiles), ir.CreateMul(batches, split));
    ir.CreateCondBr(ir.CreateICmpULT(local, count_this), selected, advance);

    ir.SetInsertPoint(advance);
    auto* next_index = ir.CreateAdd(index, ir.getInt32(1));
    index->addIncoming(next_index, advance);
    local->addIncoming(ir.CreateSub(local, count_this), advance);
    ir.CreateCondBr(ir.CreateICmpULT(next_index, count), search, done);
    ir.SetInsertPoint(selected);
    return {record, local};
}

auto fields(arguments& args) {
    return std::array{
        &args.size.m, &args.size.n, &args.size.k, &args.size.batches,
        &args.a.base, &args.a.stride, &args.a.batch_stride,
        &args.b.base, &args.b.stride, &args.b.batch_stride,
        &args.c.base, &args.c.stride, &args.c.batch_stride,
        &args.d.base, &args.d.stride, &args.d.batch_stride,
        &args.output.alpha, &args.output.beta, &args.output.scale, &args.output.bias,
        &args.output.bias_type, &args.output.bias_stride, &args.output.activation,
        &args.output.activation_alpha, &args.output.activation_beta
    };
}

}

routed_arguments route_arguments(ir_builder& ir, const kernel::configuration& config,
                                 llvm::Value* kernarg, llvm::Value* header, llvm::Value* packed_gsu,
                                 llvm::Value* flat_workgroup, llvm::BasicBlock* done,
                                 const launch_routes& routes) {
    const bool grouped_scalar_ab = config.epilogue == kernel::epilogue_fields::scalar_ab &&
                                   config.launch == kernel::launch_restriction::grouped_single_split;
    const bool full_epilogue = config.epilogue == kernel::epilogue_fields::scale_bias_activation ||
                               config.epilogue == kernel::epilogue_fields::device_alpha ||
                               grouped_scalar_ab;
    if (!full_epilogue && !routes.compact_grouped) {
        auto* direct = block(ir, done, "route.inline");
        auto* route = ir.CreateLShr(header, launch_route_shift, "route.type");
        auto* ordinary = ir.CreateICmpEQ(route, ir.getInt32(static_cast<unsigned>(launch_route::ordinary)));
        auto* split = ir.CreateAnd(packed_gsu, ir.getInt32(k0_gsu_encoding.count_mask));
        auto* supported_split = ir.CreateICmpEQ(split, ir.getInt32(1));
        if (config.narrow_split_workspace) {
            auto* workspace = ir.CreateICmpEQ(split,
                ir.getInt32(static_cast<unsigned>(config.narrow_split_workspace->planes)));
            supported_split = config.narrow_split_workspace->planes == kernel::split_workspace_planes::four
                ? workspace : ir.CreateOr(supported_split, workspace);
        }
        ir.CreateCondBr(ir.CreateAnd(ordinary, supported_split), direct, done);
        ir.SetInsertPoint(direct);
        return {load_arguments(ir, config.launch_layout, kernarg, header, packed_gsu, 8, config.epilogue),
                flat_workgroup, {}, nullptr};
    }
    if (routes.compact_grouped) {
        auto* valid = block(ir, done, "route.single.split");
        auto* split = ir.CreateAnd(packed_gsu, ir.getInt32(k0_gsu_encoding.count_mask));
        ir.CreateCondBr(ir.CreateICmpEQ(split, ir.getInt32(1)), valid, done);
        ir.SetInsertPoint(valid);
    }
    auto* inline_record = block(ir, done, "route.inline");
    auto* pointer_record = routes.pointer_array ? block(ir, done, "route.pointer.array") : nullptr;
    auto* inline_join = routes.pointer_array ? block(ir, done, "route.inline.join") : inline_record;
    auto* grouped = block(ir, done, "route.grouped");
    auto* packed = block(ir, done, "route.packed");
    auto* external = block(ir, done, "route.external");
    auto* joined = block(ir, done, "route.join");

    auto* route = ir.CreateLShr(header, launch_route_shift, "route.type");
    const auto is_type = [&](launch_route type) {
        return ir.CreateICmpEQ(route, ir.getInt32(static_cast<unsigned>(type)));
    };
    if (config.operands.preshuffled()) {
        auto* valid = block(ir, done, "route.preshuffled");
        auto* split = ir.CreateAnd(packed_gsu, ir.getInt32(k0_gsu_encoding.count_mask));
        auto* strided_single_split = ir.CreateAnd(
            is_type(launch_route::ordinary), ir.CreateICmpEQ(split, ir.getInt32(1)));
        ir.CreateCondBr(strided_single_split, valid, done);
        ir.SetInsertPoint(valid);
    }
    auto* is_pointer_array = is_type(launch_route::pointer_array);
    auto* is_external = is_type(launch_route::external);
    if (routes.pointer_array) {
        ir.CreateCondBr(ir.CreateOr(is_type(launch_route::ordinary), is_pointer_array), inline_record, grouped);
    } else {
        // This launch layout ends before the pointer-array byte offsets.
        auto* supported = block(ir, done, "route.supported");
        ir.CreateCondBr(is_pointer_array, done, supported);
        ir.SetInsertPoint(supported);
        ir.CreateCondBr(is_type(launch_route::ordinary), inline_record, grouped);
    }

    ir.SetInsertPoint(inline_record);
    auto inline_values = load_arguments(ir, config.launch_layout, kernarg, header, packed_gsu, 8, config.epilogue);
    constexpr std::array matrix_order{batch_field::a, batch_field::b, batch_field::c, batch_field::d};
    std::array<llvm::Value*, matrix_order.size()> byte_offsets{};
    if (routes.pointer_array) {
        ir.CreateCondBr(is_pointer_array, pointer_record, inline_join);
        ir.SetInsertPoint(pointer_record);
        for (std::size_t i = 0; i < matrix_order.size(); ++i) {
            const auto slot = batch_slot(config.launch_layout, matrix_order[i]);
            byte_offsets[i] = read_field(ir, kernarg, ir.getInt64Ty(), slot.offset,
                                         batch_offset_alignment, slot.argument.name);
        }
        ir.CreateBr(inline_join);

        ir.SetInsertPoint(inline_join);
        for (auto*& offset : byte_offsets) {
            auto* value = ir.CreatePHI(ir.getInt64Ty(), 2);
            value->addIncoming(ir.getInt64(0), inline_record);
            value->addIncoming(offset, pointer_record);
            offset = value;
        }
    }
    ir.CreateBr(joined);

    ir.SetInsertPoint(grouped);
    auto* record_ptr = read_field(ir, kernarg, ir.getPtrTy(1), launch_header_bytes, 8, "route.records");
    auto* gemms = ir.CreateAnd(header, group_count_mask, "route.count");
    auto* split = ir.CreateAnd(packed_gsu, k0_gsu_encoding.count_mask);
    const auto packed_record_layout = packed_layout(routes, grouped_scalar_ab, config.operands.encodings[0]);
    const auto selection = select_grouped_record(ir, config, record_ptr, gemms, split,
                                                 flat_workgroup, is_external, routes, packed_record_layout, done);
    ir.CreateCondBr(is_external, external, packed);

    ir.SetInsertPoint(packed);
    auto packed_values = load_arguments(ir, packed_record_layout,
                                        selection.payload, header, packed_gsu, grouped_alignment, config.epilogue);
    ir.CreateBr(joined);

    ir.SetInsertPoint(external);
    const auto external_slots = external_record_slots(routes.external);
    std::array<Slot, external_slots.size() + k1::scalar_ab_external_slots.size()> scaled_external_slots{};
    std::span<const Slot> selected_external_slots = external_slots;
    if (grouped_scalar_ab) {
        const auto scale_slots = std::ranges::copy(external_slots, scaled_external_slots.begin()).out;
        std::ranges::copy(k1::scalar_ab_external_slots, scale_slots);
        selected_external_slots = scaled_external_slots;
    }
    const layout_view external_record{selected_external_slots, routes.external.stride,
                                      routes.external.stride, grouped_alignment};
    auto external_values = load_arguments(ir, external_record, selection.payload, header,
                                          packed_gsu, grouped_alignment, config.epilogue);
    ir.CreateBr(joined);

    ir.SetInsertPoint(joined);
    const auto join = [&](llvm::Value* from_inline, llvm::Value* from_packed, llvm::Value* from_external) {
        auto* value = ir.CreatePHI(from_inline->getType(), 3);
        value->addIncoming(from_inline, inline_join);
        value->addIncoming(from_packed, packed);
        value->addIncoming(from_external, external);
        return value;
    };
    if (routes.pointer_array)
        for (auto*& offset : byte_offsets)
            offset = join(offset, ir.getInt64(0), ir.getInt64(0));
    auto* local = join(flat_workgroup, selection.local_workgroup, selection.local_workgroup);
    const auto inline_fields = fields(inline_values);
    const auto packed_fields = fields(packed_values);
    const auto external_fields = fields(external_values);
    for (std::size_t i = 0; i < inline_fields.size(); ++i)
        *inline_fields[i] = join(*inline_fields[i], *packed_fields[i], *external_fields[i]);
    if (grouped_scalar_ab) {
        inline_values.output.scalar_scale_a = join(inline_values.output.scalar_scale_a,
            packed_values.output.scalar_scale_a, external_values.output.scalar_scale_a);
        inline_values.output.scalar_scale_b = join(inline_values.output.scalar_scale_b,
            packed_values.output.scalar_scale_b, external_values.output.scalar_scale_b);
    }
    return {inline_values, local, byte_offsets, routes.pointer_array ? is_pointer_array : nullptr};
}

}
