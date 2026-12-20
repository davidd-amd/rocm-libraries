void scout_row641(const char* simulator, const char* image, const char* symbol, const char* converter,
                 unsigned prefix, bool tree, bool padded_a, bool padded_b, bool reject) {
    namespace row246 = k0_bench::gfx1250_row246;
    constexpr unsigned m = 32, n = 146, k = 10243, depth = 64, plane = m * n, parts = 19, tile = 32;
    constexpr unsigned tiles = 5, blocks = 161, grid = tiles * parts, guards = 8;
    constexpr unsigned base_blocks = 8, extra = 9;
    constexpr auto format = matrix_storage::f16;
    constexpr std::uint64_t a_base = 0x10000000, b_base = 0x18000000;
    constexpr std::uint64_t flags_address = 0x800000, allocation = 0x700000;
    constexpr auto workspace = allocation + guards * sizeof(float);
    constexpr auto destination = d_base + guards * sizeof(std::uint16_t);
    constexpr auto magic = 0xcb8727c1u, shift = 7u;
    constexpr auto converter_symbol = "Cijk_SH_BiasS_HAS_ScaleAlphaVec_PostGSU16_VW4";
    constexpr std::uint32_t flag_guard = 0x5a5aa5a5;
    const std::array flags{flag_guard, flag_guard, flag_guard, flag_guard};
    const row246::parallel_profile shape{"", {m, n}, {blocks, magic, shift, base_blocks, grid, parts},
        "", converter_symbol, 5, k, {!padded_a, !padded_b}};
    const auto [stride_a, stride_b] = shape.operand_strides();
    const auto args = row246::arguments(a_base, b_base, c_base, destination, shape);
    auto partials = args;
    partials.c = partials.d = workspace;
    const tensilelite::stream_k::words tree_schedule{blocks, magic, shift, blocks, tiles, tiles};
    auto packed = tree ? row246::pack_gemm(args, 0, tree_schedule, flags_address)
                       : row246::pack_gemm(partials, workspace, shape.schedule);
    const tensilelite::codegen::K0ConversionArguments conversion{
        destination, workspace, c_base, 0, 0, args.alpha, args.beta, 0, 0, 0,
        m, plane, m, plane, m, plane, 0, m, n, 1, parts, 0, 0, 0, 0,
    };
    std::vector<std::uint16_t> a(m * stride_a), b(n * stride_b), c(plane);
    const auto poison = encode_narrow(row246::poison, format);
    const auto padding = encode_narrow(7.0f, format);
    const std::vector<std::uint16_t> d(plane + 2 * guards, poison);
    const std::vector<float> initial(parts * plane + 2 * guards, row246::poison);
    std::vector<float> expected(parts * plane);
    for (unsigned row = 0; row < m; ++row)
        std::fill(a.begin() + row * stride_a + k, a.begin() + (row + 1) * stride_a, padding);
    for (unsigned col = 0; col < n; ++col)
        std::fill(b.begin() + col * stride_b + k, b.begin() + (col + 1) * stride_b, padding);
    // Each interval has a distinct exact sum, and each of the three final K values is live.
    for (unsigned part = 0; part < parts; ++part) {
        const auto begin = part * base_blocks + std::min(part, extra);
        const auto end = begin + base_blocks + (part < extra);
        for (unsigned block = begin; block < end; ++block) {
            const bool tail = block + 1 == blocks;
            for (unsigned row = 0; row < m; ++row)
                for (unsigned i = 0; i < (tail ? 3u : 1u); ++i) {
                    const auto at = block * depth + (tail ? i : row);
                    const auto left = float(1 + (row + i) % 4);
                    a[row * stride_a + at] = encode_narrow(left, format);
                    for (unsigned col = 0; col < n; ++col) {
                        const auto right = tail ? float(3 + (col + 7 * i) % 29) / 16
                            : float(1 + (block * 29 + row * 17 + col * 13) % 101) / 64;
                        b[col * stride_b + at] = encode_narrow(right, format);
                        expected[part * plane + col * m + row] += left * right;
                    }
                }
        }
    }
    for (unsigned col = 0; col < n; ++col)
        for (unsigned row = 0; row < m; ++row)
            c[col * m + row] = encode_narrow(float((row ^ col) % 4), format);
    if (!prefix || prefix > grid || (tree && prefix != tiles))
        throw std::invalid_argument("invalid row641 replay prefix");
    if (reject) {
        simulate(simulator, [&](const auto& upload, const auto& read, const auto& dispatch) {
            upload(std::as_bytes(std::span(d)), d_base);
            auto input = tree ? args : partials;
            const auto schedule = tree ? tree_schedule : shape.schedule;
            const auto ready = tree ? flags_address : 0;
            const auto ws = tree ? 0 : workspace;
            const auto run = [&](const auto& values, const auto& words, std::uint64_t flags, std::uint64_t work) {
                const auto packet = row246::pack_gemm(values, work, words, flags);
                dispatch({image, symbol, prefix, row246::threads, packet});
            };
            auto invalid = input;
            invalid.n = 32;
            run(invalid, schedule, ready, ws);
            invalid = input;
            invalid.k = k + 1;
            run(invalid, schedule, ready, ws);
            invalid = input;
            --invalid.stride_a;
            run(invalid, schedule, ready, ws);
            invalid = input;
            --invalid.stride_b;
            run(invalid, schedule, ready, ws);
            invalid = input;
            ++invalid.batch_b;
            run(invalid, schedule, ready, ws);
            auto words = schedule;
            --words.stream_tiles;
            run(input, words, ready, ws);
            run(input, schedule, tree ? 0 : flags_address, ws);
            if (!tree) {
                invalid = input;
                invalid.c = c_base;
                run(invalid, schedule, 0, workspace);
            }
            for (unsigned i = 0; i < d.size(); ++i)
                if (read_output(read, d_base + sizeof(std::uint16_t) * i, format) != row246::poison)
                    throw std::runtime_error("invalid row641 packet wrote D");
        }, ROCJITSU_CODE_TARGET_GFX1250, false, 4000000);
        std::cout << "row641 rejected " << (tree ? 7 : 8)
                  << " malformed packets before reading unmapped inputs, D unchanged\n";
        return;
    }
    simulate(simulator, [&](const auto& upload, const auto& read, const auto& dispatch) {
        upload(std::as_bytes(std::span(a)), a_base);
        upload(std::as_bytes(std::span(b)), b_base);
        upload(std::as_bytes(std::span(c)), c_base);
        upload(std::as_bytes(std::span(d)), d_base);
        if (tree)
            upload(std::as_bytes(std::span(flags)), flags_address);
        else
            upload(std::as_bytes(std::span(initial)), allocation);
        dispatch({image, symbol, prefix, row246::threads, packed});
        const auto check_workspace = [&] {
            for (unsigned i = 0; i < initial.size(); ++i) {
                float want = row246::poison;
                if (i >= guards && i < guards + expected.size()) {
                    const auto slot = i - guards;
                    const auto column = (slot % plane) / m;
                    const auto rank = column / tile * parts + slot / plane;
                    if (rank < prefix)
                        want = expected[slot];
                }
                const auto got = read(allocation + sizeof(float) * i);
                if (std::bit_cast<std::uint32_t>(got) != std::bit_cast<std::uint32_t>(want))
                    throw std::runtime_error("row641 prefix " + std::to_string(prefix)
                        + ", workspace slot " + std::to_string(i) + " expected " + std::to_string(want)
                        + " observed " + std::to_string(got));
            }
        };
        if (tree) {
            for (unsigned i = 0; i < flags.size(); ++i)
                if (std::bit_cast<std::uint32_t>(read(flags_address + i * sizeof(std::uint32_t))) != flags[i])
                    throw std::runtime_error("whole row641 tile tree touched flags");
        } else {
            check_workspace();
            for (unsigned i = 0; i < d.size(); ++i)
                if (read_output(read, d_base + sizeof(std::uint16_t) * i, format) != row246::poison)
                    throw std::runtime_error("row641 main wrote final D");
            if (prefix != grid)
                return;
            if (!converter)
                throw std::invalid_argument("row641 full replay needs the native VW4 converter");
            constexpr unsigned threads = 256;
            constexpr unsigned groups = (plane + threads * 4 - 1) / (threads * 4);
            const conversion_packet launch{conversion, {groups, 1, 1}, {threads, 1, 1}};
            dispatch({converter, converter_symbol, groups, threads,
                      std::as_bytes(std::span(&launch, 1)), 0x2000000, packet_base + 0x1000});
            check_workspace();
        }
        for (unsigned i = 0; i < d.size(); ++i) {
            auto want = row246::poison;
            if (i >= guards && i < guards + plane) {
                const auto slot = i - guards;
                float sum = 0;
                for (unsigned part = 0; part < parts; ++part)
                    sum += expected[part * plane + slot];
                want = rounded_output(args.alpha * sum + args.beta * decode_narrow(c[slot], format), format);
            }
            const auto got = read_output(read, d_base + sizeof(std::uint16_t) * i, format);
            if (got != want)
                throw std::runtime_error("row641 D slot " + std::to_string(i)
                    + " expected " + std::to_string(want) + " observed " + std::to_string(got));
        }
    }, ROCJITSU_CODE_TARGET_GFX1250, false, 240000000);
    std::cout << "row641 grid " << (tree ? tiles : grid) << ", prefix " << prefix
              << ", pitch " << stride_a << '/' << stride_b;
    if (tree)
        std::cout << ", " << plane << " exact FP16 D, null workspace, unchanged flags and guards\n";
    else if (prefix == grid)
        std::cout << ", " << expected.size() << " exact FP32 workspace and " << plane
                  << " exact FP16 D through PostGSU16 VW4, guards intact\n";
    else
        std::cout << ", only expected tile/rank cells written, D untouched\n";
}

void scout_row641_converter(const char* profile, const char* image, const char* symbol, bool reject) {
    constexpr unsigned m = 32, n = 146, plane = m * n, parts = 19, groups = 5, threads = 256, guards = 8;
    constexpr unsigned stride_c = m + 4, stride_d = m + 8;
    constexpr auto format = matrix_storage::f16;
    constexpr float poison = -321.0f;
    constexpr std::uint64_t workspace = 0x700000;
    constexpr std::uint64_t final_d = d_base + guards * sizeof(std::uint16_t);
    const auto sentinel = encode_narrow(poison, format);
    const auto variation = [](unsigned index) { return float(int(index % 17) - 8) / 64; };
    const auto c_value = [](unsigned row, unsigned col) { return float((row ^ col) % 7) / 2; };
    // Cancelling plane 0 with plane 15 isolates the fractional contributions in the last chunk.
    constexpr std::array<float, parts> terms{
        16777216.0f, 1.0f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        -16777216.0f, 0.5f, -0.25f, 0.125f,
    };
    std::vector<float> workspace_values(parts * plane);
    for (unsigned part = 0; part < parts; ++part)
        for (unsigned slot = 0; slot < plane; ++slot)
            workspace_values[part * plane + slot] = terms[part] + (part + 1 == parts ? variation(slot) : 0.0f);
    std::vector<std::uint16_t> c(stride_c * n, sentinel);
    const std::vector<std::uint16_t> d(stride_d * n + 2 * guards, sentinel);
    for (unsigned col = 0; col < n; ++col)
        for (unsigned row = 0; row < m; ++row)
            c[col * stride_c + row] = encode_narrow(c_value(row, col), format);
    for (const auto beta : {0.25f, -0.0f}) {
        const tensilelite::codegen::K0ConversionArguments conversion{
            final_d, workspace, beta != 0 ? c_base : 0, 0, 0, 0.5f, beta, 0, 0, 0,
            stride_d, stride_d * n, m, plane, stride_c, stride_c * n, 0, m, n, 1, parts, 0, 0, 0, 0,
        };
        simulate(profile, [&](const auto& upload, const auto& read, const auto& dispatch) {
            if (!reject) {
                upload(std::as_bytes(std::span(workspace_values)), workspace);
                if (beta != 0)
                    upload(std::as_bytes(std::span(c)), c_base);
            }
            upload(std::as_bytes(std::span(d)), d_base);
            const auto run = [&](const auto& input) {
                const conversion_packet packet{input, {groups, 1, 1}, {threads, 1, 1}};
                dispatch({image, symbol, groups, threads, std::as_bytes(std::span(&packet, 1)),
                          0x2000000, packet_base + 0x1000});
            };
            if (reject) {
                auto invalid = conversion;
                --invalid.split_count;
                run(invalid);
                invalid = conversion;
                ++invalid.split_count;
                run(invalid);
                invalid = conversion;
                --invalid.size_n;
                run(invalid);
                invalid = conversion;
                ++invalid.stride_w2;
                run(invalid);
            } else {
                run(conversion);
            }
            for (unsigned index = 0; index < d.size(); ++index) {
                float expected = poison;
                if (!reject && index >= guards) {
                    const auto slot = index - guards;
                    const auto row = slot % stride_d, col = slot / stride_d;
                    if (row < m && col < n)
                        expected = rounded_output(0.5f * (0.375f + variation(col * m + row))
                            + beta * c_value(row, col), format);
                }
                const auto actual = read_output(read, d_base + index * sizeof(std::uint16_t), format);
                if (actual != expected)
                    throw std::runtime_error("row641 ordered converter D " + std::to_string(index)
                        + " expected " + std::to_string(expected) + " observed " + std::to_string(actual));
            }
            if (!reject)
                for (unsigned slot = 0; slot < workspace_values.size(); ++slot)
                    if (read(workspace + slot * sizeof(float)) != workspace_values[slot])
                        throw std::runtime_error("row641 converter modified workspace");
        }, ROCJITSU_CODE_TARGET_GFX1250, false, 18000000);
    }
    if (reject)
        std::cout << "row641 converter rejected 18/20 planes, wrong N and wrong workspace pitch with inputs unmapped\n";
    else
        std::cout << "row641 VW4 ordered 19-plane fold matched 9344 FP16 outputs, padded C/D and beta-zero null C\n";
}
