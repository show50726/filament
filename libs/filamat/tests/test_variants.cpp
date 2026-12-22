/*
 * Copyright (C) 2026 The Android Open Source Project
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

#include "MaterialVariants.h"

#include <private/filament/Variant.h>

#include <filament/MaterialEnums.h>

#include <backend/DriverEnums.h>

#include <utils/Slice.h>

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <vector>

namespace filamat {

namespace {

using filament::UserVariantFilterBit;
using filament::UserVariantFilterMask;

bool containsVariant(std::vector<Variant> const& variants, filament::Variant const variant,
        filament::backend::ShaderStage const stage) {
    return std::any_of(variants.begin(), variants.end(), [variant, stage](Variant const& item) {
        return item.variant == variant && item.stage == stage;
    });
}

TEST(Variant, DepthVariantsAreIndependentOfLighting) {
    using V = filament::Variant;

    for (std::size_t key = 0; key < filament::VARIANT_COUNT; key++) {
        V const variant(static_cast<V::type_t>(key));
        if (V::isValidDepthVariant(variant)) {
            EXPECT_EQ(V::filterVariant(variant, false), variant);
            EXPECT_EQ(V::filterVariant(variant, true), variant);
        }
    }
}

TEST(Variant, UnlitDepthMomentsCanBeExplicitlyFiltered) {
    using V = filament::Variant;
    using filament::backend::ShaderStage;

    V const depthMoments(V::DEP | V::MNT);
    std::vector<filamat::Variant> const unlit =
            filamat::determineSurfaceVariants(0, false, false);

    EXPECT_TRUE(containsVariant(unlit, depthMoments, ShaderStage::VERTEX));
    EXPECT_TRUE(containsVariant(unlit, depthMoments, ShaderStage::FRAGMENT));

    constexpr UserVariantFilterMask VSM_FILTER =
            UserVariantFilterMask(UserVariantFilterBit::VSM);
    std::vector<filamat::Variant> const withoutVsm =
            filamat::determineSurfaceVariants(VSM_FILTER, false, false);

    EXPECT_FALSE(containsVariant(withoutVsm, depthMoments, ShaderStage::VERTEX));
    EXPECT_FALSE(containsVariant(withoutVsm, depthMoments, ShaderStage::FRAGMENT));
}

TEST(Variant, SpecialSsrVariantIsDistinctAndFilterable) {
    using V = filament::Variant;
    constexpr UserVariantFilterMask SSR_FILTER = uint32_t(UserVariantFilterBit::SSR);
    constexpr UserVariantFilterMask SHADOW_RECEIVER_FILTER =
            uint32_t(UserVariantFilterBit::SHADOW_RECEIVER);
    constexpr UserVariantFilterMask VSM_FILTER = uint32_t(UserVariantFilterBit::VSM);
    constexpr UserVariantFilterMask STE_FILTER = uint32_t(UserVariantFilterBit::STE);
    constexpr UserVariantFilterMask MOTION_VECTORS_FILTER =
            uint32_t(UserVariantFilterBit::MOTION_VECTORS);

    // The SSR sentinel is a reserved depth-variant encoding.
    EXPECT_EQ(V::SPECIAL_SSR_VARIANT, V::type_t(V::DEP | V::STE | V::MOT));

    V const ssr(V::SPECIAL_SSR_VARIANT);
    EXPECT_TRUE(V::isSSRVariant(ssr));
    EXPECT_TRUE(V::isValidSurfaceVariant(ssr));
    EXPECT_TRUE(V::isValid(ssr));
    EXPECT_FALSE(V::isValidStandardVariant(ssr));
    EXPECT_FALSE(V::isValidDepthVariant(ssr));
    EXPECT_FALSE(V::isMotionVectorsVariant(ssr));
    EXPECT_FALSE(V::isShadowSampler2DVariant(ssr));
    EXPECT_FALSE(V::isDepthMomentsVariant(ssr));
    EXPECT_FALSE(V::isPickingVariant(ssr));
    EXPECT_FALSE(V::isStereoVariant(ssr));
    EXPECT_FALSE(ssr.hasStereo());
    EXPECT_EQ(V::filterVariant(ssr, true), ssr);
    EXPECT_EQ(V::filterVariant(ssr, false), ssr);
    EXPECT_EQ(V::filterVariantFragment(ssr), V(V::SPECIAL_SSR_VARIANT));
    EXPECT_EQ(V::filterUserVariant(ssr, SHADOW_RECEIVER_FILTER), ssr);
    EXPECT_EQ(V::filterUserVariant(ssr, VSM_FILTER), ssr);
    EXPECT_EQ(V::filterUserVariant(ssr, STE_FILTER), ssr);
    EXPECT_EQ(V::filterUserVariant(ssr, MOTION_VECTORS_FILTER), ssr);
    EXPECT_EQ(V::filterUserVariant(ssr, SSR_FILTER), V(V::NO_VARIANT));

    size_t ssrVariantCount = 0;
    for (size_t key = 0; key < filament::VARIANT_COUNT; ++key) {
        V const variant(static_cast<V::type_t>(key));
        if (!V::isSSRVariant(variant)) {
            continue;
        }
        ++ssrVariantCount;
        EXPECT_FALSE(V::isValidStandardVariant(variant));
        EXPECT_FALSE(V::isValidDepthVariant(variant));
        EXPECT_TRUE(V::isValidSurfaceVariant(variant));
    }
    EXPECT_EQ(ssrVariantCount, 1u);
}

TEST(Variant, SsrSharesTheStandardVertexShader) {
    using V = filament::Variant;
    using filament::backend::ShaderStage;
    V const ssr(V::SPECIAL_SSR_VARIANT);
    EXPECT_EQ(V::filterVariantVertex(ssr), V{});

    for (bool const lit : { false, true }) {
        auto const shaders = determineSurfaceVariants(0, lit, false);
        EXPECT_TRUE(containsVariant(shaders, V{}, ShaderStage::VERTEX));
        EXPECT_FALSE(containsVariant(shaders, ssr, ShaderStage::VERTEX));
        EXPECT_TRUE(containsVariant(shaders, ssr, ShaderStage::FRAGMENT));
        auto const withoutSsr = determineSurfaceVariants(
                uint32_t(UserVariantFilterBit::SSR), lit, false);
        EXPECT_FALSE(containsVariant(withoutSsr, ssr, ShaderStage::FRAGMENT));
    }
}

TEST(Variant, SkinningFilterPreservesSurfaceShaders) {
    using V = filament::Variant;
    constexpr UserVariantFilterMask filter = uint32_t(UserVariantFilterBit::SKINNING);
    EXPECT_EQ(filter, 0x08u);
    for (size_t key = 0; key < filament::VARIANT_COUNT; ++key) {
        V const variant(static_cast<V::type_t>(key));
        if (V::isValid(variant)) {
            EXPECT_EQ(V::filterUserVariant(variant, filter), variant);
        }
    }

    for (bool const lit : { false, true }) {
        auto const all = determineSurfaceVariants(0, lit, false);
        auto const filtered = determineSurfaceVariants(filter, lit, false);
        ASSERT_EQ(filtered.size(), all.size());
        for (auto const& shader : all) {
            EXPECT_TRUE(containsVariant(filtered, shader.variant, shader.stage))
                    << "lit=" << lit << " variant=" << +shader.variant.key;
        }
    }
}

TEST(Variant, PickingBitIsReservedInStandardVariants) {
    using V = filament::Variant;

    // PCK is only meaningful in depth variants.
    auto const isStandardWithPicking = [](V const variant) {
        return !(variant.key & V::DEP) && (variant.key & V::PCK);
    };
    for (size_t key = 0; key < filament::VARIANT_COUNT; ++key) {
        V const variant(static_cast<V::type_t>(key));
        if (isStandardWithPicking(variant)) {
            EXPECT_FALSE(V::isValidStandardVariant(variant)) << +variant.key;
            EXPECT_FALSE(V::isPickingVariant(variant)) << +variant.key;
            EXPECT_TRUE(V::isReserved(variant)) << +variant.key;
        }
    }

    for (bool const isLit : { false, true }) {
        for (Variant const& item : determineSurfaceVariants(0, isLit, false)) {
            EXPECT_FALSE(isStandardWithPicking(item.variant)) << +item.variant.key;
        }
    }

    V const picking(V::PCK | V::DEP);
    EXPECT_TRUE(V::isPickingVariant(picking));
    EXPECT_TRUE(V::isValidDepthVariant(picking));
    EXPECT_EQ(V::filterVariantVertex(picking), V(V::DEP));
    EXPECT_EQ(V::filterVariantFragment(picking), picking);
}

TEST(Variant, SurfaceShaderEnumerationKeepsShadowVariantsWhenSsrIsFiltered) {
    using V = filament::Variant;
    constexpr UserVariantFilterMask SSR_FILTER = uint32_t(UserVariantFilterBit::SSR);
    constexpr UserVariantFilterMask VSM_FILTER = uint32_t(UserVariantFilterBit::VSM);
    constexpr UserVariantFilterMask SHADOW_RECEIVER_FILTER =
            uint32_t(UserVariantFilterBit::SHADOW_RECEIVER);

    std::vector<Variant> const all = determineSurfaceVariants(0, true, false);
    EXPECT_TRUE(containsVariant(all, V(V::S2D), filament::backend::ShaderStage::FRAGMENT));
    EXPECT_TRUE(containsVariant(
            all, V(V::SPECIAL_SSR_VARIANT), filament::backend::ShaderStage::FRAGMENT));

    std::vector<Variant> const withoutSsr =
            determineSurfaceVariants(SSR_FILTER, true, false);
    EXPECT_TRUE(containsVariant(
            withoutSsr, V(V::S2D), filament::backend::ShaderStage::FRAGMENT));
    EXPECT_FALSE(containsVariant(
            withoutSsr, V(V::SPECIAL_SSR_VARIANT), filament::backend::ShaderStage::FRAGMENT));

    // [vsm] removes depth-moments variants only; S2D stays for non-PCF views.
    std::vector<Variant> const withoutVsm =
            determineSurfaceVariants(VSM_FILTER, true, false);
    EXPECT_TRUE(containsVariant(
            withoutVsm, V(V::NO_VARIANT), filament::backend::ShaderStage::FRAGMENT));
    EXPECT_TRUE(containsVariant(
            withoutVsm, V(V::S2D), filament::backend::ShaderStage::FRAGMENT));
    EXPECT_FALSE(containsVariant(
            withoutVsm, V(V::DEP | V::MNT), filament::backend::ShaderStage::VERTEX));
    EXPECT_FALSE(containsVariant(
            withoutVsm, V(V::DEP | V::MNT), filament::backend::ShaderStage::FRAGMENT));
    EXPECT_TRUE(containsVariant(
            withoutVsm, V(V::SPECIAL_SSR_VARIANT), filament::backend::ShaderStage::FRAGMENT));
    // 2 vertex (stereo) + 1 fragment depth-moments shaders removed.
    EXPECT_EQ(all.size() - withoutVsm.size(), 3u);

    for (UserVariantFilterMask const filter : { UserVariantFilterMask(0), VSM_FILTER }) {
        std::vector<Variant> const unlit = determineSurfaceVariants(filter, false, false);
        EXPECT_FALSE(containsVariant(
                unlit, V(V::S2D), filament::backend::ShaderStage::FRAGMENT)) << filter;
    }

    // [shadowReceiver] keeps S2D for non-PCF views.
    std::vector<Variant> const withoutShadowReceiver =
            determineSurfaceVariants(SHADOW_RECEIVER_FILTER, true, false);
    EXPECT_TRUE(containsVariant(
            withoutShadowReceiver, V(V::S2D), filament::backend::ShaderStage::FRAGMENT));
    EXPECT_TRUE(containsVariant(
            withoutShadowReceiver, V(V::SPECIAL_SSR_VARIANT),
            filament::backend::ShaderStage::FRAGMENT));

    std::vector<Variant> const shadowMultiplier =
            determineSurfaceVariants(SSR_FILTER, false, true);
    EXPECT_TRUE(containsVariant(
            shadowMultiplier, V(V::S2D), filament::backend::ShaderStage::FRAGMENT));
}

TEST(Variant, RuntimeProgramEnumeration) {
    using V = filament::Variant;
    auto const matches = [](utils::Slice<const V> actual, utils::Slice<const V> expected) {
        return std::is_permutation(actual.begin(), actual.end(), expected.begin(), expected.end());
    };
    constexpr V lit[] = { V{}, V(V::STE), V(V::S2D), V(V::S2D | V::STE),
            V(V::SPECIAL_SSR_VARIANT) };
    constexpr V unlit[] = { V{}, V(V::STE), V(V::SPECIAL_SSR_VARIANT) };
    constexpr V depth[] = { V(V::DEP), V(V::DEP | V::STE),
            V(V::DEP | V::PCK), V(V::DEP | V::PCK | V::STE),
            V(V::DEP | V::MNT), V(V::DEP | V::MNT | V::STE), V(V::SPECIAL_MOT_VARIANT) };
    EXPECT_TRUE(matches(filament::VariantUtils::getLitVariants(), lit));
    EXPECT_TRUE(matches(filament::VariantUtils::getUnlitVariants(), unlit));
    EXPECT_TRUE(matches(filament::VariantUtils::getDepthVariants(), depth));
}

TEST(Variant, MotionVectorsVariantsAreValidDepthVariants) {
    using V = filament::Variant;
    V const mot(V::SPECIAL_MOT_VARIANT);

    // In depth variants, MOT is encoded as MNT | PCK with STE = 0
    EXPECT_EQ(V::MOT, V::type_t(V::MNT | V::PCK));
    EXPECT_EQ(V::SPECIAL_MOT_VARIANT, V::type_t(V::MNT | V::PCK | V::DEP));

    EXPECT_TRUE(V::isValidDepthVariant(mot));
    EXPECT_TRUE(V::isValid(mot));
    EXPECT_FALSE(V::isReserved(mot));
    EXPECT_FALSE(V::isValidStandardVariant(mot));
    EXPECT_FALSE(V::isValidSurfaceVariant(mot));
    EXPECT_FALSE(V::isSSRVariant(mot));
    EXPECT_FALSE(V::isDepthMomentsVariant(mot));
    EXPECT_FALSE(V::isPickingVariant(mot));
    EXPECT_FALSE(V::isStereoVariant(mot));
    EXPECT_FALSE(V::isShadowSampler2DVariant(mot));
    EXPECT_EQ(V::filterVariant(mot, true), mot);
    EXPECT_EQ(V::filterVariant(mot, false), mot);
    EXPECT_TRUE(V::isVertexVariant(mot));
    EXPECT_TRUE(V::isFragmentVariant(mot));

    for (size_t key = 0; key < filament::VARIANT_COUNT; ++key) {
        V const variant(static_cast<V::type_t>(key));
        EXPECT_EQ(V::isMotionVectorsVariant(variant), variant == mot) << key;
    }
}

TEST(Variant, MotionVectorsUserVariantFilter) {
    using V = filament::Variant;
    constexpr UserVariantFilterMask MOTION_VECTORS_FILTER =
            uint32_t(UserVariantFilterBit::MOTION_VECTORS);
    constexpr UserVariantFilterMask VSM_FILTER =
            uint32_t(UserVariantFilterBit::VSM);

    EXPECT_EQ(uint32_t(UserVariantFilterBit::MOTION_VECTORS), 0x100u);
    EXPECT_EQ(uint32_t(UserVariantFilterBit::ALL), 0x1FFu);

    V const mot(V::DEP | V::MOT);

    // the MOTION_VECTORS filter strips MOT from the motion vectors variants only
    EXPECT_EQ(V::filterUserVariant(mot, MOTION_VECTORS_FILTER), V(V::DEP));
    EXPECT_EQ(V::filterUserVariant(V(V::DEP | V::MNT), MOTION_VECTORS_FILTER), V(V::DEP | V::MNT));
    EXPECT_EQ(V::filterUserVariant(V(V::DEP | V::PCK), MOTION_VECTORS_FILTER), V(V::DEP | V::PCK));
    EXPECT_EQ(V::filterUserVariant(V(V::S2D), MOTION_VECTORS_FILTER), V(V::S2D));

    // the VSM filter leaves the motion vectors variants alone despite sharing MNT
    EXPECT_EQ(V::filterUserVariant(mot, VSM_FILTER), mot);
    EXPECT_EQ(V::filterUserVariant(V(V::DEP | V::MNT), VSM_FILTER), V(V::DEP));
    EXPECT_EQ(V::filterUserVariant(V(V::S2D), VSM_FILTER), V(V::NO_VARIANT));

    for (uint32_t bit = 1; bit <= uint32_t(UserVariantFilterBit::ALL); bit <<= 1) {
        if (bit == uint32_t(UserVariantFilterBit::MOTION_VECTORS)) {
            continue;
        }
        EXPECT_EQ(V::filterUserVariant(mot, UserVariantFilterMask(bit)), mot) << "bit " << bit;
    }
}

TEST(Variant, SurfaceShaderEnumerationContainsMotionVectorsVariants) {
    using V = filament::Variant;
    using filament::backend::ShaderStage;
    constexpr UserVariantFilterMask MOTION_VECTORS_FILTER =
            uint32_t(UserVariantFilterBit::MOTION_VECTORS);
    constexpr UserVariantFilterMask VSM_FILTER =
            uint32_t(UserVariantFilterBit::VSM);

    V const mot(V::DEP | V::MOT);

    for (bool const isLit : { true, false }) {
        std::vector<Variant> const all = determineSurfaceVariants(0, isLit, false);
        EXPECT_TRUE(containsVariant(all, mot, ShaderStage::VERTEX));
        EXPECT_TRUE(containsVariant(all, mot, ShaderStage::FRAGMENT));

        std::vector<Variant> const withoutVsm =
                determineSurfaceVariants(VSM_FILTER, isLit, false);
        EXPECT_TRUE(containsVariant(withoutVsm, mot, ShaderStage::VERTEX));
        EXPECT_TRUE(containsVariant(withoutVsm, mot, ShaderStage::FRAGMENT));

        std::vector<Variant> const withoutMotionVectors =
                determineSurfaceVariants(MOTION_VECTORS_FILTER, isLit, false);
        EXPECT_FALSE(containsVariant(withoutMotionVectors, mot, ShaderStage::VERTEX));
        EXPECT_FALSE(containsVariant(withoutMotionVectors, mot, ShaderStage::FRAGMENT));
        EXPECT_TRUE(containsVariant(withoutMotionVectors, V(V::DEP), ShaderStage::VERTEX));
        EXPECT_TRUE(containsVariant(withoutMotionVectors, V(V::DEP), ShaderStage::FRAGMENT));
        // nothing else is filtered out
        EXPECT_EQ(all.size() - withoutMotionVectors.size(), 2u);
    }
}

} // anonymous namespace

} // namespace filamat
