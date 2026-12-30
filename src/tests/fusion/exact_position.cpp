// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

// Which numbers of a vertex shader are the same on the graphics card and on the processor.

#include <array>
#include <bit>
#include <cstdlib>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "common/arch.h"
#include "fusion/gfx/exact_position.h"
#include "tests/fusion/random_program.h"
#include "video_core/pica/regs_internal.h"
#include "video_core/pica/shader_setup.h"
#include "video_core/pica/shader_unit.h"
#include "video_core/shader/generator/glsl_shader_gen.h"
#include "video_core/shader/generator/shader_gen.h"
#include "video_core/shader/generator/shader_uniforms.h"
#include "video_core/shader/shader.h"

namespace {

using namespace Fusion::PicaRegisters;
using Fusion::PicaProgram;
using Op = PicaProgram::Op;
using CompareOp = nihstro::Instruction::Common::CompareOpType::Op;

/// Writes the parts of the first output register that are the same, or "?" when nothing is known.
/// `switches` are the bools of the game.
std::string Exact(const std::function<void(PicaProgram&)>& write, u16 switches = 0) {
    PicaProgram program;
    write(program);
    const auto exact = Fusion::ExactOutputs(program.Code(), program.Swizzles(), 0, switches);
    if (!exact) {
        return "?";
    }
    std::string parts;
    for (u32 i = 0; i < 4; ++i) {
        if (((*exact >> i) & 1) != 0) {
            parts += "xyzw"[i];
        }
    }
    return parts;
}

} // Anonymous namespace

TEST_CASE("A position is known to be the same on the card and the processor",
          "[fusion][exact_position]") {
    SECTION("A matrix gives the same") {
        CHECK(Exact([](PicaProgram& p) {
                  for (u32 i = 0; i < 4; ++i) {
                      p.Add(Op::DP4, ToTemp(0, std::string_view{"xyzw"}.substr(i, 1)), Uniform(i),
                            In(0));
                  }
                  p.Mad(ToTemp(1), Temp(0), Uniform(4), Uniform(5).reg < 0x20 ? In(1) : Temp(0));
                  p.Add(Op::MOV, Out(0), Temp(1));
                  p.Flow(Op::END);
              }) == "xyzw");
    }
    SECTION("A reciprocal and a root do too") {
        for (const Op op : {Op::RCP, Op::RSQ}) {
            CHECK(Exact([op](PicaProgram& p) {
                      p.Add(op, Out(0), In(0, "w"));
                      p.Flow(Op::END);
                  }) == "xyzw");
            // All parts come from the first one
            for (const bool is_first : {true, false}) {
                CHECK(Exact([=](PicaProgram& p) {
                          p.Add(Op::LG2, ToTemp(0, "x"), In(0));
                          p.Add(Op::MOV, Out(0), In(0));
                          p.Add(op, Out(0, "yz"), Temp(0, is_first ? "xyyy" : "yxxx"));
                          p.Flow(Op::END);
                      }) == (is_first ? "xw" : "xyzw"));
            }
        }
    }
    SECTION("A logarithm does not, and nothing that comes from it does") {
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::MOV, Out(0), In(0));
                  p.Add(Op::LG2, Out(0, "w"), In(0, "w"));
                  p.Flow(Op::END);
              }) == "xyz");
        for (const Op op : {Op::EX2, Op::LG2}) {
            CHECK(Exact([op](PicaProgram& p) {
                      p.Add(op, ToTemp(0, "y"), In(0));
                      p.Add(Op::MUL, ToTemp(1), Temp(0, "xyzw"), In(1));
                      p.Add(Op::SGE, Out(0), Temp(1), In(1));
                      p.Flow(Op::END);
                  }) == "xzw");
        }
    }
    SECTION("It only counts where it is used") {
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::LG2, ToTemp(0, "x"), In(0));
                  p.Add(Op::MUL, Out(1), Temp(0, "x"), In(1));
                  p.Add(Op::MOV, Out(0), In(0));
                  p.Flow(Op::END);
              }) == "xyzw");
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::LG2, ToTemp(0, "x"), In(0));
                  p.Add(Op::MOV, ToTemp(0, "x"), In(1));
                  p.Add(Op::MOV, Out(0), Temp(0));
                  p.Flow(Op::END);
              }) == "xyzw");
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::LG2, ToTemp(0, "y"), In(0));
                  p.Add(Op::MOV, Out(0), Temp(0, "xyzy"));
                  p.Flow(Op::END);
              }) == "xz");
    }
    SECTION("Each sum reads its own parts") {
        const auto sum = [](Op op, bool is_first) {
            return Exact([=](PicaProgram& p) {
                p.Add(Op::LG2, ToTemp(0, "w"), In(0));
                p.Add(op, Out(0), is_first ? Temp(0) : In(1), is_first ? In(1) : Temp(0));
                p.Flow(Op::END);
            });
        };
        CHECK(sum(Op::DP3, true) == "xyzw");
        CHECK(sum(Op::DP3, false) == "xyzw");
        CHECK(sum(Op::DP4, true) == "");
        CHECK(sum(Op::DP4, false) == "");
        // The first one has a 1 there
        CHECK(sum(Op::DPH, true) == "xyzw");
        CHECK(sum(Op::DPH, false) == "");
        CHECK(sum(Op::DPHI, true) == "xyzw");
        CHECK(sum(Op::DPHI, false) == "");
    }
    SECTION("All ways through the program count") {
        const auto branch = [](bool first, bool second) {
            return Exact([=](PicaProgram& p) {
                p.Add(Op::LG2, ToTemp(0), In(0));
                p.Flow(Op::IFC, 3, 1);
                p.Add(first ? Op::LG2 : Op::MOV, ToTemp(0), In(1));
                p.Add(second ? Op::LG2 : Op::MOV, ToTemp(0), In(2));
                p.Add(Op::MOV, Out(0), Temp(0));
                p.Flow(Op::END);
            });
        };
        CHECK(branch(false, false) == "xyzw");
        CHECK(branch(true, false) == "");
        CHECK(branch(false, true) == "");
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::LG2, ToTemp(0), In(0));
                  p.Flow(Op::IFC, 3, 0);
                  p.Add(Op::MOV, ToTemp(0), In(1));
                  p.Add(Op::MOV, Out(0), Temp(0));
                  p.Flow(Op::END);
              }) == "");
        // The program ends in one of them
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::LG2, Out(0), In(0));
                  p.Flow(Op::IFC, 3, 0);
                  p.Flow(Op::END);
                  p.Add(Op::MOV, Out(0), In(1));
                  p.Flow(Op::END);
              }) == "");
        // A jump leaves out what makes it the same again
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::LG2, Out(0, "x"), In(0));
                  p.Flow(Op::JMPC, 3);
                  p.Add(Op::MOV, Out(0), In(1));
                  p.Add(Op::MOV, Out(1), In(1));
                  p.Flow(Op::END);
              }) == "yzw");
    }
    SECTION("The bools of the game say which way it is") {
        const auto branch = [](Op first, Op second, u16 switches) {
            return Exact(
                [=](PicaProgram& p) {
                    p.Flow(Op::IFU, 2, 1, 5);
                    p.Add(first, Out(0), In(1));
                    p.Add(second, Out(0), In(2));
                    p.Flow(Op::END);
                },
                switches);
        };
        CHECK(branch(Op::LG2, Op::MOV, 0) == "xyzw");
        CHECK(branch(Op::LG2, Op::MOV, 1 << 5) == "");
        CHECK(branch(Op::MOV, Op::LG2, 0) == "");
        CHECK(branch(Op::MOV, Op::LG2, 1 << 5) == "xyzw");
        CHECK(branch(Op::LG2, Op::MOV, 0xFFFF & ~(1 << 5)) == "xyzw");
        // There may be nothing in the second one.
        const auto one = [](u16 switches) {
            return Exact(
                [](PicaProgram& p) {
                    p.Add(Op::MOV, Out(0), In(1));
                    p.Flow(Op::IFU, 3, 0, 15);
                    p.Add(Op::LG2, Out(0, "x"), In(2));
                    p.Flow(Op::END);
                },
                switches);
        };
        CHECK(one(0x7FFF) == "xyzw");
        CHECK(one(0x8000) == "yzw");
        const auto call = [](u16 switches) {
            return Exact(
                [](PicaProgram& p) {
                    p.Add(Op::LG2, Out(0), In(0));
                    p.Flow(Op::CALLU, 3, 1, 2);
                    p.Flow(Op::END);
                    p.Add(Op::MOV, Out(0), In(0));
                },
                switches);
        };
        CHECK(call(0) == "");
        CHECK(call(1 << 2) == "xyzw");
        const auto jump = [](u32 is_inverted, u16 switches) {
            return Exact(
                [=](PicaProgram& p) {
                    p.Add(Op::MOV, Out(0), In(0));
                    p.Flow(Op::JMPU, 3, is_inverted, 3);
                    p.Add(Op::LG2, Out(0, "z"), In(1));
                    p.Add(Op::MOV, Out(0, "w"), In(1));
                    p.Flow(Op::END);
                },
                switches);
        };
        CHECK(jump(0, 0) == "xyw");
        CHECK(jump(0, 1 << 3) == "xyzw");
        CHECK(jump(1, 0) == "xyzw");
        CHECK(jump(1, 1 << 3) == "xyw");
    }
    SECTION("A loop carries it around") {
        CHECK(Exact([](PicaProgram& p) {
                  p.Flow(Op::LOOP, 3);
                  p.Add(Op::MOV, Out(0), Temp(1));
                  p.Add(Op::MOV, ToTemp(1), Temp(0));
                  p.Add(Op::LG2, ToTemp(0, "z"), In(0));
                  p.Flow(Op::END);
              }) == "xyw");
    }
    SECTION("Calls are followed") {
        const auto call = [](Op how, Op what) {
            return Exact([=](PicaProgram& p) {
                p.Add(Op::LG2, Out(0), In(0));
                p.Flow(how, 3, 1);
                p.Flow(Op::END);
                p.Add(what, Out(0), In(0));
            });
        };
        CHECK(call(Op::CALL, Op::MOV) == "xyzw");
        CHECK(call(Op::CALL, Op::LG2) == "");
        CHECK(call(Op::CALLC, Op::MOV) == "");
    }
    SECTION("What is written on one of two ways may differ") {
        // The parts of the first two output registers after a comparison with a logarithm in x, or
        // in y, and what follows
        const auto after = [](std::string_view swizzle,
                              const std::function<void(PicaProgram&)>& write) {
            PicaProgram program;
            program.Add(Op::MOV, Out(0), In(0));
            program.Add(Op::MOV, Out(1), In(0));
            program.Add(Op::LG2, ToTemp(0, "x"), In(0));
            program.Compare(CompareOp::LessThan, CompareOp::LessThan, Temp(0, swizzle), In(0));
            write(program);
            const auto exact = Fusion::ExactOutputs(program.Code(), program.Swizzles(), 0, 0);
            return exact ? static_cast<int>(*exact & 0xFF) : -1;
        };
        using Way = nihstro::Instruction::FlowControlType::Op;
        // The program begins at 4. Both ways of an IF write the same.
        const auto branch = [&](std::string_view swizzle, u32 way) {
            return after(swizzle, [=](PicaProgram& p) {
                p.Flow(Op::IFC, 6, 1, way);
                p.Add(Op::MOV, Out(0, "x"), In(1));
                p.Add(Op::MOV, Out(0, "y"), In(1));
                p.Add(Op::MOV, Out(1, "z"), In(1));
                p.Flow(Op::END);
            });
        };
        CHECK(branch("xyyy", Way::JustX) == 0xFC);
        CHECK(branch("xyyy", Way::JustY) == 0xFF);
        CHECK(branch("yxyy", Way::JustX) == 0xFF);
        CHECK(branch("yxyy", Way::JustY) == 0xFC);
        CHECK(branch("yxyy", Way::Or) == 0xFC);
        CHECK(branch("xyyy", Way::And) == 0xFC);
        CHECK(branch("yyyy", Way::Or) == 0xFF);
        // What is written afterwards is the same again, unless it comes from there.
        CHECK(after("xyyy", [](PicaProgram& p) {
                  p.Flow(Op::IFC, 6, 0, Way::JustX);
                  p.Add(Op::MOV, Out(0), In(1));
                  p.Add(Op::MOV, Out(0, "xyz"), In(2));
                  p.Flow(Op::END);
              }) == 0xF7);
        CHECK(after("xyyy", [](PicaProgram& p) {
                  p.Flow(Op::IFC, 6, 0, Way::JustX);
                  p.Add(Op::MOV, ToTemp(1, "x"), In(1));
                  p.Add(Op::MOV, Out(0), Temp(1));
                  p.Flow(Op::END);
              }) == 0xFE);
        // A comparison in there parts them again later on.
        CHECK(after("xyyy", [](PicaProgram& p) {
                  p.Flow(Op::IFC, 6, 0, Way::JustX);
                  p.Compare(CompareOp::Equal, CompareOp::Equal, In(0), In(1));
                  p.Flow(Op::IFC, 8, 0, Way::JustY);
                  p.Add(Op::MOV, Out(0, "w"), In(1));
                  p.Flow(Op::END);
              }) == 0xF7);
        // Calls
        CHECK(after("xyyy", [](PicaProgram& p) {
                  p.Flow(Op::CALLC, 7, 1, Way::JustX);
                  p.Add(Op::MOV, Out(1, "y"), In(1));
                  p.Flow(Op::END);
                  p.Add(Op::MOV, Out(0, "z"), In(1));
              }) == 0xFB);
        // A jump parts them until the place that it goes to,
        CHECK(after("xyyy", [](PicaProgram& p) {
                  p.Flow(Op::JMPC, 6, 0, Way::JustX);
                  p.Add(Op::MOV, Out(0, "x"), In(1));
                  p.Add(Op::MOV, Out(0, "y"), In(1));
                  p.Flow(Op::END);
              }) == 0xFE);
        // or until the one that another jump goes to.
        CHECK(after("xyyy", [](PicaProgram& p) {
                  p.Flow(Op::JMPC, 7, 0, Way::JustX);
                  p.Add(Op::MOV, Out(0, "x"), In(1));
                  p.Flow(Op::JMPU, 8, 1);
                  p.Add(Op::MOV, Out(0, "y"), In(1));
                  p.Add(Op::MOV, Out(0, "z"), In(1));
                  p.Flow(Op::END);
              }) == 0xFC);
        // In a loop the comparison counts for the next round.
        CHECK(after("yyyy", [](PicaProgram& p) {
                  p.Flow(Op::LOOP, 7);
                  p.Flow(Op::IFC, 7, 0, Way::JustX);
                  p.Add(Op::MOV, Out(0, "w"), In(1));
                  p.Compare(CompareOp::Equal, CompareOp::Equal, Temp(0), In(1));
                  p.Flow(Op::END);
              }) == 0xF7);
        // One of them ends, takes an address or counts.
        CHECK(after("xyyy", [](PicaProgram& p) {
                  p.Flow(Op::IFC, 6, 0, Way::JustX);
                  p.Flow(Op::END);
                  p.Flow(Op::END);
              }) == -1);
        CHECK(after("xyyy", [](PicaProgram& p) {
                  p.Flow(Op::IFC, 6, 0, Way::JustX);
                  p.Add(Op::MOVA, {0, "x"}, In(1));
                  p.Flow(Op::END);
              }) == -1);
        CHECK(after("xyyy", [](PicaProgram& p) {
                  p.Flow(Op::IFC, 7, 0, Way::JustX);
                  p.Flow(Op::LOOP, 6);
                  p.Flow(Op::NOP);
                  p.Flow(Op::END);
              }) == -1);
    }
    SECTION("What cannot be followed is not known") {
        const auto with = [](const std::function<void(PicaProgram&)>& write) {
            return Exact([&write](PicaProgram& p) {
                p.Add(Op::MOV, Out(0), In(0));
                p.Add(Op::LG2, ToTemp(0, "x"), In(0));
                write(p);
                p.Flow(Op::NOP);
                p.Flow(Op::END);
            });
        };
        CHECK(with([](PicaProgram& p) { p.Flow(Op::NOP); }) == "xyzw");
        CHECK(with([](PicaProgram& p) { p.Add(Op::MOVA, {0, "x"}, Temp(0)); }) == "?");
        CHECK(with([](PicaProgram& p) { p.Add(Op::MOVA, {0, "y"}, Temp(0)); }) == "xyzw");
        CHECK(with([](PicaProgram& p) {
                  p.Compare(CompareOp::Equal, CompareOp::Equal, Temp(0), In(0));
              }) == "xyzw");
        CHECK(with([](PicaProgram& p) {
                  p.Compare(CompareOp::Equal, CompareOp::Equal, Temp(0, "yzzz"), In(0));
              }) == "xyzw");
        CHECK(with([](PicaProgram& p) { p.Flow(Op::JMPC, 1); }) == "?");
        CHECK(with([](PicaProgram& p) { p.Flow(Op::JMPU, 1, 1); }) == "?");
        CHECK(with([](PicaProgram& p) { p.Flow(Op::BREAKC); }) == "?");
        CHECK(with([](PicaProgram& p) { p.Flow(Op::EMIT); }) == "?");
        CHECK(with([](PicaProgram& p) { p.Flow(Op::CALL, 0, 4); }) == "?");
        // One loop in another
        CHECK(with([](PicaProgram& p) {
                  p.Flow(Op::LOOP, 4);
                  p.Flow(Op::LOOP, 4);
                  p.Flow(Op::NOP);
              }) == "?");
    }
    SECTION("What the JIT or GLSL make something else of is not known") {
        // The JIT cannot end in what was called.
        CHECK(Exact([](PicaProgram& p) {
                  p.Flow(Op::CALL, 2, 2);
                  p.Flow(Op::END);
                  p.Add(Op::MOV, Out(0), In(0));
                  p.Flow(Op::END);
              }) == "?");
        // GLSL goes on in the second way when there is a jump to what comes after it, even when
        // nobody jumps.
        const auto jump = [](u32 target) {
            return Exact(
                [=](PicaProgram& p) {
                    p.Flow(Op::IFU, 4, 1, 0);
                    p.Flow(Op::JMPU, target, 0, 1);
                    p.Add(Op::MOV, Out(0), In(1));
                    p.Add(Op::MOV, Out(1), In(1));
                    p.Add(Op::MOV, Out(0), In(2));
                    p.Flow(Op::NOP);
                    p.Flow(Op::END);
                },
                1);
        };
        CHECK(jump(3) == "xyzw");
        CHECK(jump(5) == "?");
        // A jump behind one that is always taken
        const auto dead = [](u32 target) {
            return Exact([=](PicaProgram& p) {
                p.Add(Op::MOV, Out(0), In(0));
                p.Flow(Op::JMPU, 4, 1);
                p.Flow(Op::JMPU, target, 0);
                p.Flow(Op::NOP);
                p.Flow(Op::IFU, 7, 0);
                p.Add(Op::MOV, Out(1), In(1));
                p.Add(Op::MOV, Out(0), In(1));
                p.Flow(Op::END);
            });
        };
        CHECK(dead(4) == "xyzw");
        CHECK(dead(6) == "?");
        // What is behind the end does not count.
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::MOV, Out(0), In(0));
                  p.Flow(Op::END);
                  p.Flow(Op::JMPU, 1);
              }) == "xyzw");
        // The JIT writes each instruction once, and jumps over the second way.
        const auto call = [](u32 begin) {
            return Exact([=](PicaProgram& p) {
                p.Flow(Op::JMPU, 4, 1);
                p.Flow(Op::IFU, 3, 1);
                p.Add(Op::MOV, Out(0), In(1));
                p.Add(Op::MOV, Out(0), In(2));
                p.Flow(Op::CALL, begin, 1);
                p.Flow(Op::END);
                p.Add(Op::MOV, Out(0), In(2));
            });
        };
        CHECK(call(6) == "xyzw");
        CHECK(call(2) == "?");
        PicaProgram program;
        program.Flow(Op::LOOP, 2);
        program.Flow(Op::NOP);
        program.Flow(Op::NOP);
        program.Add(Op::MOV, Out(0), In(0));
        program.Flow(Op::END);
        CHECK_FALSE(Fusion::ExactOutputs(program.Code(), program.Swizzles(), 1, 0));
        CHECK_FALSE(Fusion::ExactOutputs(program.Code(), program.Swizzles(), 2, 0));
        CHECK(Fusion::ExactOutputs(program.Code(), program.Swizzles(), 3, 0));
        // There are only six ways to compare.
        for (const u32 way : {5u, 6u, 7u}) {
            const auto compare = [=](bool is_first) {
                return Exact([=](PicaProgram& p) {
                    p.Add(Op::MOV, Out(0), In(0));
                    p.Compare(is_first ? static_cast<CompareOp>(way) : CompareOp::Equal,
                              is_first ? CompareOp::Equal : static_cast<CompareOp>(way), In(0),
                              In(1));
                    p.Flow(Op::END);
                });
            };
            CHECK(compare(true) == (way == 5 ? "xyzw" : "?"));
            CHECK(compare(false) == (way == 5 ? "xyzw" : "?"));
        }
    }
    SECTION("A jump into the middle of a block is not lost") {
        // The one that jumps still has what the logarithm gave.
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::LG2, Out(0), In(0));
                  p.Flow(Op::JMPC, 4);
                  p.Add(Op::MOV, Out(0), In(1));
                  p.Flow(Op::IFU, 6, 0, 1);
                  p.Add(Op::MOV, Out(1), In(1));
                  p.Add(Op::MOV, Out(2), In(1));
                  p.Flow(Op::END);
              }) == "?");
        // The block may only be there for the jump.
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::MOV, Out(0), In(0));
                  p.Flow(Op::JMPC, 5);
                  p.Flow(Op::END);
                  p.Flow(Op::IFU, 6, 1, 1);
                  p.Flow(Op::NOP);
                  p.Add(Op::MOV, Out(1), In(1));
                  p.Add(Op::MOV, Out(0), In(1));
                  p.Flow(Op::END);
              }) == "?");
        // To the end of the block is as usual.
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::LG2, Out(0, "x"), In(0));
                  p.Flow(Op::JMPC, 4);
                  p.Flow(Op::IFU, 4, 0, 1);
                  p.Add(Op::MOV, Out(0), In(1));
                  p.Add(Op::MOV, Out(1), In(1));
                  p.Flow(Op::END);
              }) == "yzw");
    }
    SECTION("A block that is longer than what it is in is not followed") {
        // The JIT leaves what was called in the middle of the block, and GLSL does all of it.
        CHECK(Exact([](PicaProgram& p) {
                  p.Add(Op::LG2, Out(0), In(0));
                  p.Flow(Op::CALL, 3, 2);
                  p.Flow(Op::END);
                  p.Flow(Op::IFU, 6, 0, 1);
                  p.Add(Op::MOV, Out(1), In(1));
                  p.Add(Op::MOV, Out(0), In(1));
              }) == "?");
    }
    SECTION("A program that branches without an end is given up") {
        CHECK(Exact([](PicaProgram& p) {
                  // Each calls the next one two times
                  for (u32 i = 0; i < 1000; ++i) {
                      p.Flow(Op::CALL, p.Here() + 2, 250);
                      p.Flow(Op::CALL, p.Here() + 1, 250);
                  }
                  p.Flow(Op::END);
              }) == "?");
    }
}

TEST_CASE("The position is looked for where the game puts it", "[fusion][exact_position]") {
    using Semantic = Pica::RasterizerRegs::VSOutputAttributes::Semantic;
    auto regs = std::make_unique<Pica::RegsInternal>();
    // The second attribute is register 5
    regs->vs.output_mask.Assign((1 << 2) | (1 << 5));
    regs->rasterizer.vs_output_total.Assign(2);
    auto& color = regs->rasterizer.vs_output_attributes[0];
    color.map_x.Assign(Semantic::COLOR_R);
    color.map_y.Assign(Semantic::COLOR_G);
    color.map_z.Assign(Semantic::COLOR_B);
    color.map_w.Assign(Semantic::COLOR_A);
    auto& position = regs->rasterizer.vs_output_attributes[1];
    position.map_x.Assign(Semantic::POSITION_Y);
    position.map_y.Assign(Semantic::POSITION_X);
    position.map_z.Assign(Semantic::POSITION_Z);
    position.map_w.Assign(Semantic::INVALID);
    CHECK(Fusion::IsPositionExact(*regs, u64{0x7} << 20));
    CHECK_FALSE(Fusion::IsPositionExact(*regs, u64{0x3} << 20));
    CHECK_FALSE(Fusion::IsPositionExact(*regs, ~(u64{0x1} << 20)));
    CHECK_FALSE(Fusion::IsPositionExact(*regs, 0xF << 8));
    position.map_w.Assign(Semantic::POSITION_W);
    CHECK_FALSE(Fusion::IsPositionExact(*regs, u64{0x7} << 20));
    CHECK(Fusion::IsPositionExact(*regs, u64{0xF} << 20));
    // The last one counts, and has no register
    regs->rasterizer.vs_output_total.Assign(3);
    regs->rasterizer.vs_output_attributes[2] = position;
    CHECK_FALSE(Fusion::IsPositionExact(*regs, ~u64{0}));
}

#if CITRA_ARCH(x86_64) || CITRA_ARCH(arm64)

TEST_CASE("What is called the same does not change with the logarithms",
          "[fusion][exact_position]") {
    const char* wanted = std::getenv("FUSION3DS_ROUNDS");
    const int rounds = wanted ? std::atoi(wanted) : 2000;
    std::mt19937 random{static_cast<u32>(rounds)};
    RandomProgram writer{random};
    auto engine = Pica::CreateEngine(true);
    std::uniform_real_distribution<float> numbers{-20.0f, 20.0f};
    const auto random_vector = [&] {
        const auto number = [&] { return Pica::f24::FromFloat32(numbers(random)); };
        return Common::Vec4<Pica::f24>{number(), number(), number(), number()};
    };

    int known = 0;
    int exact_parts = 0;
    int parts = 0;
    int changed_parts = 0;
    for (int round = 0; round < rounds; ++round) {
        if (round % 1000 == 0) {
            engine = Pica::CreateEngine(true); // It keeps what it has compiled
        }
        const PicaProgram program =
            writer.Write({.arithmetic = 6 + round % 30, .compares = round % 2 == 0 ? 1u : 4u});

        // The same program with another one in place of each instruction that a card does in its
        // own way
        Pica::ProgramCode other = program.Code();
        for (u32& code : other) {
            nihstro::Instruction instr = {code};
            const std::array ops{Op::LG2, Op::EX2, Op::LG2};
            for (std::size_t i = 0; i + 1 < ops.size(); ++i) {
                if (instr.opcode.Value().EffectiveOpCode() == ops[i]) {
                    instr.opcode = nihstro::OpCode{ops[i + 1]};
                    break;
                }
            }
            code = instr.hex;
        }

        const auto setup = std::make_unique<Pica::ShaderSetup>();
        const auto other_setup = std::make_unique<Pica::ShaderSetup>();
        setup->UpdateProgramCode(program.Code());
        setup->UpdateSwizzleData(program.Swizzles());
        other_setup->UpdateProgramCode(other);
        other_setup->UpdateSwizzleData(program.Swizzles());
        for (int run = 0; run < 4; ++run) {
            u16 switches = 0;
            for (auto& uniform : setup->uniforms.f) {
                uniform = random_vector();
            }
            for (std::size_t i = 0; i < setup->uniforms.b.size(); ++i) {
                setup->uniforms.b[i] = random() % 2 != 0;
                switches |= static_cast<u16>(setup->uniforms.b[i] ? 1 << i : 0);
            }
            for (auto& uniform : setup->uniforms.i) {
                uniform = {static_cast<u8>(random() % 4), static_cast<u8>(random() % 8),
                           static_cast<u8>(random() % 4), 0};
            }
            other_setup->uniforms = setup->uniforms;
            Pica::ShaderUnit unit;
            for (auto& input : unit.input) {
                input = random_vector();
            }
            Pica::ShaderUnit other_unit;
            other_unit.input = unit.input;
            engine->SetupBatch(*setup, 0);
            engine->Run(*setup, unit);
            engine->SetupBatch(*other_setup, 0);
            engine->Run(*other_setup, other_unit);
            u64 changed = 0;
            for (u32 part = 0; part < 12; ++part) {
                const float a = unit.output[0][part / 4][part % 4].ToFloat32();
                const float b = other_unit.output[0][part / 4][part % 4].ToFloat32();
                if (std::bit_cast<u32>(a) != std::bit_cast<u32>(b)) {
                    changed |= u64{1} << part;
                }
            }
            parts += 12;
            changed_parts += std::popcount(changed);
            const auto exact =
                Fusion::ExactOutputs(program.Code(), program.Swizzles(), 0, switches);
            if (exact) {
                ++known;
                exact_parts += std::popcount(*exact & 0xFFF);
                INFO("Round " << round << ", run " << run);
                CHECK((*exact & changed) == 0);
            }
        }
    }
    INFO(known << " of " << rounds * 4 << " runs are known, " << exact_parts << " of " << parts
               << " parts are the same, " << changed_parts << " changed");
    // Otherwise the test above says little
    CHECK(known > rounds * 2);
    CHECK(exact_parts > parts / 10);
    CHECK(changed_parts > parts / 10);
    WARN(known << " of " << rounds * 4 << " runs are known, " << exact_parts << " of " << parts
               << " parts are the same, " << changed_parts << " changed");
}

#endif

TEST_CASE("Shaders only calculate as the processor does when it is asked for",
          "[fusion][exact_position]") {
    using namespace Pica::Shader::Generator;
    const std::string trivial = GLSL::GenerateTrivialVertexShader(true, true);
    CHECK(trivial.find("exact") == std::string::npos);
    CHECK(trivial.find("precise") == std::string::npos);
    const std::string exact_trivial = GLSL::GenerateTrivialVertexShader(true, true, true);
    CHECK(exact_trivial.find("precise") != std::string::npos);
    CHECK(exact_trivial.find("SanitizeVertex(vert") == std::string::npos);

    std::mt19937 random{4};
    const PicaProgram program =
        RandomProgram{random}.Write({.has_flow = false}, [](PicaProgram& p) {
            p.Add(Op::RCP, Out(0, "x"), In(0));
            p.Add(Op::RSQ, Out(0, "y"), In(0));
        });
    auto regs = std::make_unique<Pica::RegsInternal>();
    regs->vs.output_mask.Assign(7);
    regs->rasterizer.vs_output_total.Assign(3);
    Pica::ShaderSetup setup;
    setup.UpdateProgramCode(program.Code());
    setup.UpdateSwizzleData(program.Swizzles());
    const PicaVSConfig config{*regs, setup};
    ExtraVSConfig extra{};
    extra.use_clip_planes = true;
    extra.separable_shader = true;
    const std::string normal = GLSL::GenerateVertexShader(setup, config, extra);
    REQUIRE_FALSE(normal.empty());
    CHECK(normal.find("exact") == std::string::npos);
    CHECK(normal.find("precise") == std::string::npos);
    extra.exact = true;
    const std::string exact = GLSL::GenerateVertexShader(setup, config, extra);
    CHECK(exact.find("exact_add") != std::string::npos);
    CHECK(exact.find("EmitPosition(vtx_pos)") != std::string::npos);
    // The compiler of a graphics card sees no other way to add and to multiply, except for the
    // number of a register
    std::string body = exact.substr(exact.find("bool exec_shader()"));
    const std::string_view number = "base_index + fixed_offset";
    body.erase(body.find(number), number.size());
    CHECK(body.find(" + ") == std::string::npos);
    CHECK(body.find(" * ") == std::string::npos);
    CHECK(body.find("dot(") == std::string::npos);
    CHECK(body.find(" / ") == std::string::npos);
    CHECK(body.find("inversesqrt(") == std::string::npos);
    CHECK(body.find("exact_rcp(") != std::string::npos);
}

TEST_CASE("Intel's driver sees no loop without an end and no infinite number",
          "[fusion][exact_position]") {
    using namespace Pica::Shader::Generator;
    PicaProgram program;
    program.Compare(CompareOp::LessThan, CompareOp::LessThan, In(0), In(1));
    program.Flow(Op::JMPC, 3, 0, 10); // If the first comparison was right
    program.Add(Op::RSQ, ToTemp(0), Temp(1));
    program.Add(Op::MOV, Out(0), Temp(0));
    program.Flow(Op::END);
    auto regs = std::make_unique<Pica::RegsInternal>();
    regs->vs.output_mask.Assign(1);
    regs->rasterizer.vs_output_total.Assign(1);
    Pica::ShaderSetup setup;
    setup.UpdateProgramCode(program.Code());
    setup.UpdateSwizzleData(program.Swizzles());
    setup.uniforms.b.fill(true);
    VSPicaUniformData uniforms;
    uniforms.SetFromRegs(setup);
    CHECK(uniforms.b == 0xFFFF);

    const PicaVSConfig config{*regs, setup};
    ExtraVSConfig extra{};
    const auto has = [&](std::string_view text) {
        return GLSL::GenerateVertexShader(setup, config, extra).find(text) != std::string::npos;
    };
    CHECK(has("while (true)"));
    extra.bounded_jumps = true;
    CHECK_FALSE(has("while (true)"));
    CHECK(has("turn < 32768"));
    extra.bounded_jumps = false;
    extra.exact = true;
    CHECK_FALSE(has("while (true)"));
    CHECK_FALSE(has("(sign | 0x7F800000u);"));
    CHECK_FALSE(has("(0x7FC00000u);"));
}
