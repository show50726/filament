/*
 * Copyright (C) 2015 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef TNT_FILABRIDGE_VARIANT_H
#define TNT_FILABRIDGE_VARIANT_H

#include <filament/MaterialEnums.h>

#include <utils/bitset.h>
#include <utils/compiler.h>
#include <utils/Slice.h>

#include <stddef.h>
#include <stdint.h>

namespace filament {
static constexpr size_t VARIANT_BITS = 4;
static constexpr size_t VARIANT_COUNT = 1 << VARIANT_BITS;

using VariantList = utils::bitset<uint64_t, (VARIANT_COUNT + 63) / 64>;

// IMPORTANT: update filterVariant() when adding more variants
// Also be sure to update formatVariantString inside CommonWriter.cpp
struct Variant {
    using type_t = uint8_t;

    Variant() noexcept = default;
    Variant(Variant const& rhs) noexcept = default;
    Variant& operator=(Variant const& rhs) noexcept = default;
    constexpr explicit Variant(type_t key) noexcept : key(key) { }

    // DEP: Depth only
    // PCK: Picking (depth)
    // MNT: Output depth moments (depth)
    // MOT: Output motion vectors (depth)
    // S2D: Sampler type for shadows (0: samplerShadowArray, 1: sampler2DArray) (standard)
    // STE: Stereo rendering
    //
    //   X: either 1 or 0
    //                            +-----+-----+-----+-----+
    // Variant                    | S2D |  0  | DEP | STE |   16
    //                            +-----+-----+-----+-----+
    //                              MNT   PCK
    //                              \--MOT--/
    //
    // Note that public UserVariantFilterBit keeps the old 8-bit values for API compatibility.
    // Public MOTION_VECTORS (0x100) is translated to the internal MOT encoding below.
    //
    // Standard variants:
    //                            +-----+-----+-----+-----+
    //                            | S2D |  0  |  0  | STE |    4
    //                            +-----+-----+-----+-----+
    //      Vertex shader            0     0     0     X
    //    Fragment shader            X     0     0     0
    //           Reserved            X     1     0     X      [-4] (PCK)
    //
    // SSR variant:
    //                            +-----+-----+-----+-----+
    //                            | MNT | PCK | DEP | STE |    1
    //                            +-----+-----+-----+-----+
    //                SSR            1     1     1     1
    //
    // Depth variants:
    //                            +-----+-----+-----+-----+
    //                            | MNT | PCK |  1  | STE |    8 - 1 = 7
    //                            +-----+-----+-----+-----+
    //       Vertex depth            X     0     1     X
    //      Vertex motion            1     1     1     0
    //     Fragment depth            0     X     1     0
    //     Fragment depth            1     0     1     0
    //    Fragment motion            1     1     1     0
    //                SSR            1     1     1     1      [  -1]
    //
    // 12 variants used (4 standard + 1 SSR + 6 depth + 1 motion vectors), 4 reserved
    //
    // note: a valid variant can be neither a valid vertex nor a valid fragment variant
    //       (e.g.: S2D|STE variants), the proper bits are filtered appropriately,
    //       see filterVariantVertex(), filterVariantFragment().

    type_t key = 0u;

    // when adding more bits, update RenderPass::CommandKey and RenderPass::PrimitiveInfo as needed
    // when adding more bits, update VARIANT_BITS
    static constexpr type_t STE   = 0x01; // stereo rendering
    static constexpr type_t DEP   = 0x02; // depth only variants
    static constexpr type_t PCK   = 0x04; // picking (depth only, reserved in standard variants)
    static constexpr type_t S2D   = 0x08; // sampler type
    static constexpr type_t MNT   = 0x08; // variance shadow maps
    static constexpr type_t MOT   = MNT | PCK; // motion vectors (depth variants only, mono only)

    static constexpr type_t NO_VARIANT         = 0u;

    // special variants (variants that use the reserved space)
    static constexpr type_t SPECIAL_SSR_VARIANT = MNT | PCK | DEP | STE;
    static constexpr type_t SPECIAL_SSR_MASK =
        STE | MNT | PCK | DEP;

    static constexpr type_t SPECIAL_MOT_VARIANT = MNT | PCK | DEP;
    static constexpr type_t SPECIAL_MOT_MASK =
        STE | MNT | PCK | DEP;

    // PCK is only meaningful in depth variants, standard variants must not have it.
    static constexpr type_t STANDARD_MASK      = DEP | PCK;
    static constexpr type_t STANDARD_VARIANT   = 0u;

    static constexpr type_t DEPTH_MASK         = DEP;
    static constexpr type_t DEPTH_VARIANT      = DEP;

    // this mask filters out the lighting variants
    static constexpr type_t UNLIT_MASK         = STE;

    constexpr bool hasStereo() const noexcept    { return !isSSRVariant(*this) && (key & STE); }

    void setPicking(bool v) noexcept             { set(v, PCK); }
    void setShadowSampler2D(bool v) noexcept     { set(v, S2D); }
    void setDepthMoments(bool v) noexcept        { set(v, MNT); }
    void setStereo(bool v) noexcept              { set(v, STE); }
    // only meaningful for mono depth variants, MOT is MNT | PCK
    void setMotionVectors(bool v) noexcept       { set(v, MOT); }

    static constexpr bool isMotionVectorsVariant(Variant variant) noexcept {
        // In depth variants, MOT is MNT | PCK with STE = 0 (mono only).
        return (variant.key & SPECIAL_MOT_MASK) == SPECIAL_MOT_VARIANT;
    }

    static constexpr bool isValidDepthVariant(Variant variant) noexcept {
        // SSR uses the stereo encoding of the mono-only motion vectors variant.
        return ((variant.key & DEPTH_MASK) == DEPTH_VARIANT) && !isSSRVariant(variant);
    }

    static constexpr bool isValidStandardVariant(Variant variant) noexcept {
        return (variant.key & STANDARD_MASK) == STANDARD_VARIANT;
    }

    static constexpr bool isSSRVariant(Variant variant) noexcept {
        return (variant.key & SPECIAL_SSR_MASK) == SPECIAL_SSR_VARIANT;
    }

    static constexpr bool isValidSurfaceVariant(Variant variant) noexcept {
        return isValidStandardVariant(variant) || isSSRVariant(variant);
    }

    static constexpr bool isVertexVariant(Variant variant) noexcept {
        return filterVariantVertex(variant) == variant;
    }

    static constexpr bool isFragmentVariant(Variant variant) noexcept {
        return filterVariantFragment(variant) == variant;
    }

    static constexpr bool isReserved(Variant variant) noexcept {
        return !isValid(variant);
    }

    static constexpr bool isValid(Variant variant) noexcept {
        return isValidSurfaceVariant(variant) || isValidDepthVariant(variant);
    }

    static constexpr bool isShadowSampler2DVariant(Variant variant) noexcept {
        return (variant.key & (S2D | DEP)) == S2D;
    }

    static constexpr bool isDepthMomentsVariant(Variant variant) noexcept {
        return (variant.key & (MNT | PCK | DEP)) == (MNT | DEP);
    }

    static constexpr bool isPickingVariant(Variant variant) noexcept {
        return (variant.key & (MNT | PCK | DEP)) == (PCK | DEP);
    }

    static constexpr bool isStereoVariant(Variant variant) noexcept {
        return variant.hasStereo();
    }

    static constexpr Variant filterVariantVertex(Variant variant) noexcept {
        if (isSSRVariant(variant)) {
            return {};
        }
        if (isValidStandardVariant(variant)) {
            return variant & STE;
        }
        if (isMotionVectorsVariant(variant)) {
            return Variant(SPECIAL_MOT_VARIANT);
        }
        if ((variant.key & DEPTH_MASK) == DEPTH_VARIANT) {
            return variant & (STE | MNT | DEP);
        }
        return {};
    }

    static constexpr Variant filterVariantFragment(Variant variant) noexcept {
        if (isSSRVariant(variant)) {
            return Variant(SPECIAL_SSR_VARIANT);
        }
        if ((variant.key & STANDARD_MASK) == STANDARD_VARIANT) {
            return variant & S2D;
        }
        if ((variant.key & DEPTH_MASK) == DEPTH_VARIANT) {
            // Only VSM, PICKING & MOTION_VECTORS (MNT | PCK) affect the fragment shader's
            // DEPTH variant
            return variant & (MNT | PCK | DEP);
        }
        return {};
    }

    static constexpr Variant filterVariant(Variant variant, bool isLit) noexcept {
        if (isSSRVariant(variant) || isValidDepthVariant(variant)) {
            return variant;
        }

        if (!isLit) {
            // when the shading mode is unlit, remove all the lighting variants
            return variant & UNLIT_MASK;
        }

        return variant;
    }

    constexpr bool operator==(Variant rhs) const noexcept {
        return key == rhs.key;
    }

    constexpr bool operator!=(Variant rhs) const noexcept {
        return key != rhs.key;
    }

    constexpr Variant operator & (type_t rhs) const noexcept {
        return Variant(key & rhs);
    }

    static Variant filterUserVariant(
            Variant variant, UserVariantFilterMask filterMask) noexcept;

    template <typename T>
    UTILS_NOINLINE friend T& operator<<(T& out, Variant variant) noexcept {
        if (variant.key == 0) {
            return out << "(none)";
        }
        if (isSSRVariant(variant)) {
            return out << "(SSR)";
        }
        out << "(";
        bool first = true;
        auto print = [&](const char* name) {
            if (!first) out << " | ";
            out << name;
            first = false;
        };
        if (variant.key & STE) print("STE");
        if (variant.key & DEP) {
            if (isMotionVectorsVariant(variant)) {
                print("MOT");
            } else {
                if (variant.key & MNT) print("MNT");
                if (variant.key & PCK) print("PCK");
            }

            print("DEP");
        } else {
            if (variant.key & S2D) print("S2D");
            // reserved in standard variants, but print it so invalid variants are visible
            if (variant.key & PCK) print("PCK");
        }

        return out << ")";
    }

private:
    void set(bool v, type_t mask) noexcept {
        key = (key & ~mask) | (v ? mask : type_t(0));
    }
};

namespace VariantUtils {
// list of lit variants
utils::Slice<const Variant> getLitVariants() noexcept UTILS_PURE;
// list of unlit variants
utils::Slice<const Variant> getUnlitVariants() noexcept UTILS_PURE;
// list of depth variants
utils::Slice<const Variant> getDepthVariants() noexcept UTILS_PURE;
// list of post process variants
utils::Slice<const Variant> getPostProcessVariants() noexcept UTILS_PURE;
}

} // namespace filament

#endif // TNT_FILABRIDGE_VARIANT_H
