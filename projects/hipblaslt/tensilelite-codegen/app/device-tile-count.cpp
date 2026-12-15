// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT

static_assert(sizeof(unsigned) == 4);

extern "C" unsigned tensilelite_tile_count(unsigned extent, unsigned tile_width)
{
    // The generator validates the width. Division first avoids an overflowing round-up.
    return extent / tile_width + static_cast<unsigned>(extent % tile_width != 0);
}
