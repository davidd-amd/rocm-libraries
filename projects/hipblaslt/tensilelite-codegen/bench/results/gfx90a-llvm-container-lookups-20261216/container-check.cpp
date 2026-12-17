// Copyright Advanced Micro Devices, Inc., or its affiliates.
// SPDX-License-Identifier: MIT
#include "llvm/ADT/FoldingSet.h"
#include "llvm/ADT/SmallPtrSet.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <random>

namespace {

template<unsigned LocalSize>
void check_pointer_set() {
    constexpr unsigned key_count = 4096;
    std::array<unsigned, key_count> keys{};
    std::array<bool, key_count> expected{};
    llvm::SmallPtrSet<unsigned *, LocalSize> actual;
    std::mt19937 rng(1137 + LocalSize);
    unsigned size = 0;
    for (unsigned i = 0; i != 300000; ++i) {
        const unsigned key = rng() % key_count;
        switch (rng() % 13) {
        case 0:
        case 1:
        case 2:
        case 3:
        case 4:
            if (actual.insert(&keys[key]).second == expected[key])
                std::abort();
            size += !expected[key];
            expected[key] = true;
            break;
        case 5:
        case 6:
        case 7:
            if (actual.erase(&keys[key]) != expected[key])
                std::abort();
            size -= expected[key];
            expected[key] = false;
            break;
        case 8:
        case 9:
        case 10:
            if (actual.contains(&keys[key]) != expected[key])
                std::abort();
            break;
        case 11:
            if (i % 127 == 0) {
                actual.clear();
                expected.fill(false);
                size = 0;
            }
            break;
        case 12:
            if (i % 83 == 0) {
                unsigned visited = 0;
                std::array<bool, key_count> seen{};
                for (const auto *ptr : actual) {
                    const unsigned id = ptr - keys.data();
                    if (!expected[id] || seen[id])
                        std::abort();
                    seen[id] = true;
                    ++visited;
                }
                if (visited != size)
                    std::abort();
                if (i % 166 == 0)
                    actual.reserve(size + 128);
            }
            break;
        }
        if (actual.size() != size)
            std::abort();
    }
    std::cout << "pointer_set\t" << LocalSize << "\t300000\n";
}

struct node : llvm::FoldingSetNode {
    unsigned identity = 0;
    void Profile(llvm::FoldingSetNodeID &id) const {
        id.AddInteger(identity);
        id.AddInteger(identity << 2);
    }
};

void check_folding_set() {
    constexpr unsigned key_count = 4096;
    std::array<node, key_count> nodes{};
    std::array<bool, key_count> expected{};
    llvm::FoldingSet<node> actual;
    std::mt19937 rng(3884);
    unsigned size = 0;
    for (unsigned i = 0; i != key_count; ++i)
        nodes[i].identity = i;
    for (unsigned i = 0; i != 300000; ++i) {
        const unsigned key = rng() % key_count;
        llvm::FoldingSetNodeID id;
        nodes[key].Profile(id);
        void *position = nullptr;
        auto *match = actual.FindNodeOrInsertPos(id, position);
        if (match != (expected[key] ? &nodes[key] : nullptr))
            std::abort();
        if (rng() % 5 == 0) {
            if (match) {
                if (!actual.RemoveNode(match))
                    std::abort();
                expected[key] = false;
                --size;
            }
        } else if (!match) {
            if (!position)
                std::abort();
            actual.InsertNode(&nodes[key], position);
            expected[key] = true;
            ++size;
        }
        if (actual.size() != size)
            std::abort();
    }
    std::cout << "folding_set\t4096\t300000\n";
}

}

int main() {
    check_pointer_set<4>();
    check_pointer_set<8>();
    check_pointer_set<32>();
    check_folding_set();
}
