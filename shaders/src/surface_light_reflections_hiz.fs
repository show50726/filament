//------------------------------------------------------------------------------
// Screen-space reflections, hierarchical depth (Hi-Z) tracing
//------------------------------------------------------------------------------

#if defined(MATERIAL_HAS_REFLECTIONS)

// Walk cells in projected pixel space using device depth (reversed-Z in [0, 1]), which is linear
// in screen-space parameter t for both perspective and orthographic projections. Avoids divisions
// inside the loop; Q and k reconstruct the view-space hit point once on intersection.
int traceHiZ(const highp sampler2D depthBuffer, highp vec3 start, highp vec3 delta,
        highp vec3 q0, highp vec3 q1, highp float k0, highp float k1,
        float thickness, int maxLevel, int maxSteps,
        out highp vec3 hit, out float hitConfidence) {
    hitConfidence = 1.0;
    highp ivec2 size = textureSize(depthBuffer, 0);
    highp vec2 fsize = vec2(size);
    highp float span = max(abs(delta.x), abs(delta.y));
    if (span <= 1.0) {
        return SSR_RAY_END;
    }

    // Skip the origin pixel. At exact cell boundaries, pick the cell ahead of the ray.
    highp float t = 1.0 / span;
    bvec2 negative = lessThan(delta.xy, vec2(0.0));
    highp vec2 absDelta = abs(delta.xy);
    bvec2 hasDelta = greaterThan(absDelta, vec2(1e-12));
    highp vec2 inv = mix(vec2(0.0), sign(delta.xy) / max(absDelta, vec2(1e-12)), hasDelta);
    highp float invZ = abs(delta.z) > 1e-12 ? 1.0 / delta.z : 0.0;

    // Clip to the depth buffer bounds up front so rays leaving the screen terminate cleanly.
    highp vec2 bound = mix(fsize, vec2(0.0), negative);
    highp vec2 boundT = mix(vec2(1.0), (bound - start.xy) * inv, hasDelta);
    highp float tMax = min(1.0, min(boundT.x, boundT.y));
    if (t >= tMax) {
        return SSR_OFFSCREEN;
    }

    highp mat4 vfc = getViewFromClipMatrix();
    highp float p22 = vfc[2].z;
    highp float p32 = vfc[3].z;
    highp float p23 = vfc[2].w;
    highp float p33 = vfc[3].w;
    const highp float preventDiv0 = 1.0 / 16777216.0;

    highp vec2 p = start.xy + delta.xy * t;
    highp float rayZ0 = start.z + delta.z * t;
    int level = 0;
    for (int i = 0; i < maxSteps; ++i) {
        highp ivec2 pixel = ivec2(mix(floor(p), ceil(p) - 1.0, negative));
        if (any(lessThan(pixel, ivec2(0))) || any(greaterThanEqual(pixel, size))) {
            return SSR_OFFSCREEN;
        }

        highp int width = 1 << level;
        highp ivec2 count = max(ivec2(1), size >> level);
        highp ivec2 cell = min(pixel >> level, count - 1);
        // The last cell also covers any trailing texels folded in during odd-sized reductions.
        highp vec2 cellLower = vec2(cell * width);
        highp vec2 cellUpper = mix(vec2((cell + 1) * width), fsize, equal(cell + 1, count));
        highp vec2 edge = mix(cellUpper, cellLower, negative);
        // Subtract before scaling: inv is huge for nearly axis-aligned rays.
        highp vec2 crossing = mix(vec2(2.0), (edge - start.xy) * inv, hasDelta);
        highp float end = max(t, min(tMax, min(crossing.x, crossing.y)));

        highp float depth = texelFetch(depthBuffer, cell, level).r;
        highp float rayZ1 = start.z + delta.z * end;
        highp float minZ = min(rayZ0, rayZ1);
        bool behindSurface = false;
        if (depth > 0.0 && minZ <= depth) {
            // Only the nearest depth is known until we reach a single texel.
            if (level > 0) {
                // When receding, advance straight to the cell's nearest depth plane before
                // descending so we skip empty sub-cells in front of the occluder.
                if (delta.z < -1e-12 && rayZ0 > depth) {
                    t = clamp((depth - start.z) * invZ, t, end);
                    p = clamp(start.xy + delta.xy * t, cellLower, cellUpper);
                    rayZ0 = start.z + delta.z * t;
                }
                --level;
                continue;
            }
            highp float maxZ = max(rayZ0, rayZ1);
            // Cross-multiplied view-space thickness test: nr/dr >= ns/ds - thickness (ds, dr > 0).
            highp float ns = depth * p22 + p32;
            highp float ds = max(depth * p23 + p33, preventDiv0);
            highp float nr = maxZ * p22 + p32;
            highp float dr = max(maxZ * p23 + p33, preventDiv0);
            if (nr * ds >= (ns - thickness * ds) * dr) {
                highp float hitT = abs(delta.z) > 1e-12 ?
                        clamp((depth - start.z) * invZ, t, end) : t;
                hit = mix(q0, q1, hitT) / mix(k0, k1, hitT);
                if (maxZ < depth && thickness > 0.0) {
                    highp float penetration = ns / ds - nr / dr;
                    float c = 1.0 - smoothstep(0.0, thickness, float(penetration));
                    hitConfidence = c * c;
                }
                return SSR_HIT;
            }
            behindSurface = true;
        }
        if (end >= tMax) {
            return tMax < 1.0 ? SSR_OFFSCREEN : (depth == 0.0 ? SSR_NO_DEPTH : SSR_RAY_END);
        }
        // Snap crossed axes to avoid revisiting a cell due to round-off.
        t = end;
        p = mix(start.xy + delta.xy * t, edge, lessThanEqual(crossing, vec2(t)));
        rayZ0 = rayZ1;
        // At level zero a ray behind the surface would immediately descend again if the next cell
        // shares this occluder. Advance at pixel resolution instead.
        if (!behindSurface) {
            level = min(level + 1, maxLevel);
        }
    }
    return SSR_MAX_STEPS;
}

#endif // MATERIAL_HAS_REFLECTIONS
