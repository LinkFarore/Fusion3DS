// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <map>
#include <memory>
#include <random>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include "core/arm/fastinterp/fastinterp_cache.h"

using Core::FastInterp::BasicBlock;
using Core::FastInterp::BlockCache;

namespace {

constexpr u32 PageSize = 0x1000;

/// Code whose words change, and what the cache has decoded of it. A block is right when the words
/// it was made from are still there.
struct Model {
    explicit Model(u32 base_, u32 pages) : base(base_), words(pages * PageSize / 4) {}

    u32 End() const {
        return base + static_cast<u32>(words.size()) * 4;
    }

    std::vector<u32> Read(u32 start, u32 end) const {
        const auto first = words.begin() + (start - base) / 4;
        return {first, first + (end - start) / 4};
    }

    /// What ARM_FastInterp::RunBlock does before it executes a block
    BasicBlock* Run(u32 pc, u32 length) {
        bool was_hit = false;
        BasicBlock* block = cache->LookupOrAllocate(pc, was_hit);
        if (!was_hit) {
            block->inst_count = 1;
            block->end_pc = std::min(pc + length, End());
            decoded[pc] = Read(pc, block->end_pc);
        }
        return block;
    }

    bool IsRight(const BasicBlock& block) const {
        return block.inst_count != 0 && decoded.at(block.start_pc).size() != 0 &&
               decoded.at(block.start_pc) == Read(block.start_pc, block.end_pc);
    }

    /// The game changes its code and says so. Returns whether the whole cache was walked.
    bool Write(u32 start, u32 length) {
        for (u32 address = start & ~3u; address < start + length && address < End(); address += 4) {
            words[(address - base) / 4] = ++version;
        }
        return cache->InvalidateRange(start, length);
    }

    /// Everything the cache still knows, by address
    std::vector<u32> Known() {
        std::vector<u32> known;
        for (const auto& [pc, content] : decoded) {
            if (cache->Lookup(pc)) {
                known.push_back(pc);
            }
        }
        return known;
    }

    u32 base;
    u32 version = 0;
    std::vector<u32> words;
    std::map<u32, std::vector<u32>> decoded;
    std::unique_ptr<BlockCache> cache = std::make_unique<BlockCache>();
};

/// The longest block: 30 single instructions and one made of three
constexpr u32 LongestBlock = 33 * 4;

} // namespace

TEST_CASE("BlockCache never keeps code that has changed", "[core][arm]") {
    // Fewer pages than the cache can hold and more, so that blocks also push each other out
    const u32 pages = GENERATE(3u, 24u);
    Model model{0x00100000, pages};
    std::mt19937 random{20261228 + pages};
    const auto pick = [&random](u32 below) { return static_cast<u32>(random() % below); };

    BasicBlock* last = nullptr;
    u32 wrong_blocks = 0;
    u32 wrong_chains = 0;
    u32 missed_pages = 0;
    u32 walks = 0;
    for (u32 round = 0; round < 60; ++round) {
        for (u32 i = 0; i < 1500; ++i) {
            const u32 pc = model.base + pick(static_cast<u32>(model.words.size())) * 4;
            BasicBlock* block = model.Run(pc, (1 + pick(LongestBlock / 4)) * 4);
            wrong_blocks += model.IsRight(*block) ? 0 : 1;
            // The interpreter goes to the next block through this pointer, as long as that one is
            // for the right address and has instructions.
            if (block->chain_target && block->chain_target->inst_count != 0 &&
                !model.IsRight(*block->chain_target)) {
                ++wrong_chains;
            }
            if (last && !last->chain_target) {
                last->chain_target = block;
            }
            last = block;
        }
        for (u32 i = 0; i < 10; ++i) {
            // Mostly single words, as in a module that is loaded, sometimes whole pages
            const u32 length = pick(4) != 0 ? 4 : 1 + pick(std::min<u32>(pages, 5) * PageSize);
            const u32 start = model.base + pick(static_cast<u32>(model.words.size()) * 4);
            const std::vector<u32> before = model.Known();
            const u32 from = (start & ~(PageSize - 1)) - PageSize;
            const bool needed = std::ranges::any_of(
                before, [&](u32 pc) { return pc >= from && pc < start + length; });
            const bool walked = model.Write(start, length);
            walks += walked ? 1 : 0;
            // Blocks in a page without a mark would not be seen
            missed_pages += needed && !walked ? 1 : 0;
            for (const u32 pc : model.Known()) {
                wrong_blocks += model.IsRight(*model.cache->Lookup(pc)) ? 0 : 1;
            }
        }
        if (round % 20 == 19) {
            model.cache->Clear();
            last = nullptr;
            REQUIRE(model.Known().empty());
        }
    }
    REQUIRE(wrong_blocks == 0);
    REQUIRE(wrong_chains == 0);
    REQUIRE(missed_pages == 0);
    REQUIRE(walks > 100);

    // Every page that still has a block has a mark
    for (const u32 pc : model.Known()) {
        if (model.cache->Lookup(pc)) {
            REQUIRE(model.cache->InvalidateRange(pc, 4));
            REQUIRE(model.cache->Lookup(pc) == nullptr);
        }
    }
}

TEST_CASE("BlockCache walks once for all words of a page", "[core][arm]") {
    constexpr u32 Pages = 16;
    Model model{0x00400000, Pages};
    for (u32 pc = model.base; pc < model.End(); pc += 64) {
        model.Run(pc, 64);
    }

    SECTION("the next word finds nothing") {
        REQUIRE(model.Write(model.base + 5 * PageSize + 0x100, 4));
        REQUIRE_FALSE(model.Write(model.base + 5 * PageSize + 0x104, 4));
        REQUIRE_FALSE(model.Write(model.base + 5 * PageSize + 0x0FC, 4));
        REQUIRE_FALSE(model.Write(model.base + 5 * PageSize, 4));
        // Code that is decoded again is seen again
        model.Run(model.base + 5 * PageSize + 0x200, 64);
        REQUIRE(model.Write(model.base + 5 * PageSize + 0x104, 4));
    }

    SECTION("a whole module, word by word") {
        u32 walks = 0;
        for (u32 address = model.base; address < model.End(); address += 4) {
            walks += model.Write(address, 4) ? 1 : 0;
        }
        REQUIRE(walks <= Pages);
        REQUIRE(model.Known().empty());
    }

    SECTION("pages further away keep their blocks") {
        REQUIRE(model.Write(model.base + 5 * PageSize, 4));
        const std::vector<u32> known = model.Known();
        REQUIRE(known.size() == (Pages - 2) * PageSize / 64);
        REQUIRE(std::ranges::none_of(known, [&](u32 pc) {
            return pc >= model.base + 4 * PageSize && pc < model.base + 6 * PageSize;
        }));
    }
}

TEST_CASE("BlockCache at both ends of the address space", "[core][arm]") {
    const auto cache = std::make_unique<BlockCache>();
    const auto add = [&cache](u32 pc) {
        bool was_hit = false;
        BasicBlock* block = cache->LookupOrAllocate(pc, was_hit);
        block->inst_count = 1;
        block->end_pc = pc + 4;
    };
    add(0);
    add(0x2000);
    add(0xFFFFFFF0);

    REQUIRE_FALSE(cache->InvalidateRange(0, 0));
    REQUIRE(cache->InvalidateRange(0xFFFFFFF0, 0x1000)); // Ends behind the last address
    REQUIRE(cache->Lookup(0xFFFFFFF0) == nullptr);
    REQUIRE(cache->Lookup(0) != nullptr);
    REQUIRE(cache->InvalidateRange(0, 4));
    REQUIRE(cache->Lookup(0) == nullptr);
    REQUIRE(cache->Lookup(0x2000) != nullptr);
    REQUIRE(cache->InvalidateRange(0, 0xFFFFFFFF));
    REQUIRE(cache->Lookup(0x2000) == nullptr);
    REQUIRE_FALSE(cache->InvalidateRange(0x2000, 4));
}
