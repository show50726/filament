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

// Screen-space adaptation of Circular Occluder Ray-Traced Ambient Occlusion.
// https://github.com/carbonengine/CORTAO
// Trace disks directly instead of requiring a packed normal pyramid and lookup tables.
// Opposite azimuths cancel lateral bias in the unoccluded bent normal. Uniform projected
// disk area gives cosine-weighted rays, so every bit has the same weight.
const vec3 kCortaoRays[16] = vec3[16](
        vec3( 0.250000,  0.000000, 0.968246),
        vec3(-0.250000,  0.000000, 0.968246),
        vec3(-0.319290,  0.292496, 0.901388),
        vec3( 0.319290, -0.292496, 0.901388),
        vec3( 0.048872, -0.556877, 0.829156),
        vec3(-0.048872,  0.556877, 0.829156),
        vec3( 0.402444,  0.524918, 0.750000),
        vec3(-0.402444, -0.524918, 0.750000),
        vec3(-0.738535, -0.130636, 0.661438),
        vec3( 0.738535,  0.130636, 0.661438),
        vec3( 0.699605, -0.445031, 0.559017),
        vec3(-0.699605,  0.445031, 0.559017),
        vec3(-0.234004,  0.870484, 0.433013),
        vec3( 0.234004, -0.870484, 0.433013),
        vec3(-0.446271, -0.859268, 0.250000),
        vec3( 0.446271,  0.859268, 0.250000));

void circularOccluderAmbientOcclusion(out float occlusion, out vec3 bentNormal,
        highp vec2 uv, highp vec3 origin, vec3 normal) {
    precision highp float;

    occlusion = 0.0;
    bentNormal = normal;
    if (materialParams.projectionScaleRadius <= 0.0) {
        return;
    }

    float count = materialParams.cortaoParams.z;
    float radiusFactor = materialParams.cortaoParams.x;
    float cap = materialParams.cortaoParams.y;
    float pixelSize = -origin.z / materialParams.projectionScale;
    float radius = min(materialParams.projectionScaleRadius / -origin.z,
            0.2 * materialParams.resolution.y);
    vec2 pixel = floor(uv * materialParams.resolution.xy);
    float noise = fract(52.982 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
    float phase = 2.0 * PI * noise;
    vec2 dir = vec2(cos(phase), sin(phase));
    vec3 axis = abs(normal.z) < 0.99 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 x = normalize(cross(axis, normal));
    // Rotate the ray set independently of the spiral to avoid locking hits to its spokes.
    float rotation = PI * fract(dot(pixel, vec2(0.754877666, 0.569840296)));
    vec3 tangent = cos(rotation) * x + sin(rotation) * cross(normal, x);
    mat3 localFromView = transpose(mat3(tangent, cross(normal, tangent), normal));

    highp uint hits = 0u;
    float jitter = fract(dot(pixel, vec2(0.32471796, 0.61803399)));
    for (float i = 0.0; i < count; i += 1.0) {
        // Golden-angle spiral with quadratic spacing to resolve contact shadows.
        float t = (i + jitter) / count;
        float offset = max(1.0, radius * t * t);
        vec2 st = uv + round(dir * offset) * materialParams.resolution.zw;
        dir = mat2(-0.737369, 0.675490, -0.675490, -0.737369) * dir;
        if (any(lessThan(st, vec2(0.0))) || any(greaterThanEqual(st, vec2(1.0)))) {
            continue;
        }

        float depth = sampleDepth(materialParams_depth, st, 0.0);
        if (depth == 0.0) {
            continue;
        }
        vec3 position = computeViewSpacePositionFromDepth(st, linearizeDepth(depth),
                materialParams.positionParams);
        vec3 center = localFromView * (position - origin);
        float d2 = dot(center, center);
        if (d2 * materialParams.invRadiusSquared >= 1.0 || center.z <= 0.01 * sqrt(d2)) {
            continue;
        }

        vec3 n = computeViewSpaceNormalMediumQ(materialParams_depth, st, position,
                materialParams.resolution.zw, materialParams.positionParams);
        // Match the annulus area per sample (2 * offset * dOffset/di), compensating
        // for foreshortening while limiting the footprint at grazing angles.
        float slope = max(0.25, abs(dot(n, normalize(position))));
        float area = max(1.0, 4.0 * offset * radius * t / count);
        // A disk containing the receiver can shadow an entire hemisphere at grazing angles.
        float diskRadius2 = min(cap * cap * d2,
                radiusFactor * radiusFactor * area * pixelSize * pixelSize / slope);
        vec3 diskNormal = localFromView * n;
        float plane = dot(diskNormal, center);

        // Two-sided ray/disk intersection. Multiply through by the squared ray/plane
        // denominator to avoid division for nearly parallel rays.
        for (int j = 0; j < 16; ++j) {
            vec3 ray = kCortaoRays[j];
            float denom = dot(diskNormal, ray);
            vec3 delta = plane * ray - denom * center;
            if (plane * denom > 0.0 && plane * plane * materialParams.invRadiusSquared <
                    denom * denom && dot(delta, delta) <= diskRadius2 * denom * denom) {
                hits |= 1u << uint(j);
            }
        }
    }

    occlusion = float(bitCount(hits)) / 16.0;
#if COMPUTE_BENT_NORMAL
    vec3 visible = vec3(0.0);
    for (int j = 0; j < 16; ++j) {
        if ((hits & (1u << uint(j))) == 0u) {
            visible += kCortaoRays[j];
        }
    }
    if (visible.z > 0.0) {
        bentNormal = transpose(localFromView) * normalize(visible);
    }
#endif
}
