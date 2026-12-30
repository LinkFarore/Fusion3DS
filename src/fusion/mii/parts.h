// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "common/common_types.h"
#include "common/vector_math.h"

/// The parts that Miis are made of: heads, hair, eyes and so on.
namespace Fusion::Miis {

/// The lists of parts in CFL_Res.dat, in the order of the file.
enum class PartList : u32 {
    Beard,     ///< Models from here on
    HairExtra, ///< What is not hair: hats and hair ties
    Head,      ///< With the places of hair, nose and beard
    Forehead,  ///< Skin that shows where the hair ends. Two for each hairstyle, or none
    Glasses,   ///< The sheet for the pictures of glasses
    Hair,      ///< Two for each hairstyle: the usual one, and one that fits under a hat
    Face,      ///< The sheet for eyes, brows, mouth and so on. One for each head
    NoseLine,  ///< The sheet for the line of a nose
    Nose,
    HairExtraPicture, ///< Pictures from here on
    Eye,
    Brow,
    Stubble, ///< Beards 4 and 5 are only a shadow
    Wrinkle,
    Makeup,
    GlassesPicture,
    Mole,
    Mouth,
    Mustache,
    NoseLinePicture,
    Count,
};
constexpr u32 FirstPicture = static_cast<u32>(PartList::HairExtraPicture);

struct Model {
    std::vector<Common::Vec3f> points;
    std::vector<Common::Vec3f> normals; ///< As many as there are points
    std::vector<Common::Vec2f> coords;  ///< As many as there are points, or none
    std::vector<u16> indices;           ///< Triangles
    /// Of a head: where hair, nose and beard are
    std::array<Common::Vec3f, 3> places{};

    bool IsEmpty() const {
        return indices.empty();
    }
};

/// A picture with colors from 0 to 1, multiplied by their alpha. The first row is the upper one.
struct Picture {
    u32 width = 0;
    u32 height = 0;
    /// What lies left and right of the picture, and above and below it
    enum class Wrap : u8 { Edge, Repeat, Mirror };
    std::array<Wrap, 2> wraps{};
    std::vector<Common::Vec4f> pixels;

    bool IsEmpty() const {
        return pixels.empty();
    }
    /// u to the right and v down, from 0 to 1. Clear outside of it.
    Common::Vec4f Sample(float u, float v) const;
    /// The same, but goes on outside of the picture as `wraps` says.
    Common::Vec4f SampleOnSurface(float u, float v) const;
};

/// A file with parts, ours or that of a console. Whatever is in it, reading is safe: a part that is
/// damaged or missing is an empty one.
class Parts {
public:
    /// From the contents of CFL_Res.dat.
    static std::optional<Parts> Read(std::vector<u8> file);
    /// From the RomFS that holds CFL_Res.dat.
    static std::optional<Parts> ReadRomFS(std::span<const u8> romfs);

    /// The contents of CFL_Res.dat.
    std::span<const u8> File() const {
        return data;
    }
    /// The RomFS as games read it.
    std::vector<u8> ToRomFS() const;

    u32 Count(PartList list) const;
    Model GetModel(PartList list, u32 index) const;
    Picture GetPicture(PartList list, u32 index) const;

private:
    std::span<const u8> Find(PartList list, u32 index) const;

    std::vector<u8> data;
};

/// Our own parts.
std::shared_ptr<const Parts> OwnParts();

/// The parts that games get when the system title with them is not installed: a CFL_Res.dat from
/// the player's console in the folder "sysdata" if there is one, else our own.
std::shared_ptr<const Parts> PlayersOrOwnParts();

/// The parts that games get: those of the installed system title, or else as above.
std::shared_ptr<const Parts> PartsInUse();

/// Whose parts PartsInUse() are.
enum class Source {
    Own,
    PlayersFile, ///< The CFL_Res.dat in "sysdata"
    Console,     ///< The installed system title, which comes before all others
};
Source SourceInUse();

enum class Import {
    Done,
    WrongFile, ///< Damaged, encrypted, or something else
    NotSaved,  ///< The file is good, but cannot be written to "sysdata"
};
/// Takes over the parts from a player's console into "sysdata". The file is CFL_Res.dat, or the
/// decrypted system title that holds it. Unless it is done, nothing has changed.
Import ImportParts(const std::string& path);

/// Back to our own parts. The player's file stays in "sysdata" under another name.
bool SetPlayersPartsAside();

} // namespace Fusion::Miis
