//------------------------------------------------------------------------------
// Screen-space reflections
//------------------------------------------------------------------------------

#if defined(MATERIAL_HAS_REFLECTIONS)

const int SSR_FLAG_SNAP_ORIGIN = 1;
const int SSR_FLAG_HIZ = 2;

const int SSR_HIT = 0;
const int SSR_MAX_STEPS = 1;
const int SSR_OFFSCREEN = 2;
const int SSR_RAY_END = 3;
const int SSR_NO_DEPTH = 4;

vec4 getSsrTraceStatusColor(int status) {
    if (status == SSR_HIT)        return vec4(0.0, 1.0, 0.0, 1.0);
    if (status == SSR_MAX_STEPS)  return vec4(1.0, 0.0, 0.0, 1.0);
    if (status == SSR_OFFSCREEN)  return vec4(0.0, 0.0, 1.0, 1.0);
    if (status == SSR_NO_DEPTH)   return vec4(0.0, 1.0, 1.0, 1.0);
    return vec4(1.0, 1.0, 0.0, 1.0);
}

// Copied from depthUtils.fs
highp float linearizeDepth(highp float depth) {
    // Our far plane is at infinity, which causes a division by zero below, which in turn
    // causes some issues on some GPU. We workaround it by replacing "infinity" by the closest
    // value representable in  a 24 bit depth buffer.
    const highp float preventDiv0 = 1.0 / 16777216.0;
    highp mat4 p = getViewFromClipMatrix();
    // this works with perspective and ortho projections, for a perspective projection
    // this resolves to -near/depth, for an ortho projection this resolves to depth*(far - near) - far
    return (depth * p[2].z + p[3].z) / max(depth * p[2].w + p[3].w, preventDiv0);
}

// Defined in surface_light_reflections_linear.fs
int traceLinear(const highp sampler2D vsZBuffer, highp vec2 P0, highp vec2 P1,
        highp vec3 Q0, highp vec3 Q1, highp float k0, highp float k1,
        const highp float vsOriginZ, const float vsZThickness, const float stride,
        const float jitterFraction, const highp float maxSteps, out highp vec3 vsHitPoint);

// Defined in surface_light_reflections_hiz.fs
int traceHiZ(const highp sampler2D depthBuffer, highp vec3 start, highp vec3 delta,
        highp vec3 q0, highp vec3 q1, highp float k0, highp float k1,
        float thickness, int maxLevel, int maxSteps,
        out highp vec3 hit, out float hitConfidence);

// Clips the ray to the near plane, projects it, and traces it with one of the tracers above.
// The setup is adapted from McGuire and Mara, see surface_light_reflections_linear.fs for the
// license.
int traceScreenSpaceRay(const highp vec3 vsOrigin, const highp vec3 vsDirection,
        highp_mat4 uvFromViewMatrix, const highp sampler2D vsZBuffer,
        const float vsZThickness, const highp float nearPlaneZ, const float stride,
        const float jitterFraction, const highp float maxSteps, const float maxRayTraceDistance,
        const bool hiZ, const int maxHiZLevel,
        out highp vec3 vsHitPoint, out float hitConfidence) {
    vsHitPoint = vsOrigin;
    hitConfidence = 1.0;

    if (vsOrigin.z >= nearPlaneZ) {
        return SSR_RAY_END;
    }

    // Clip ray to a near plane in 3D (doesn't have to be *the* near plane, although that would be a
    // good idea)
    highp float rayLength = ((vsOrigin.z + vsDirection.z * maxRayTraceDistance) > nearPlaneZ) ?
            (nearPlaneZ - vsOrigin.z) / vsDirection.z : maxRayTraceDistance;
    if (rayLength <= 0.0) {
        return SSR_RAY_END;
    }
    highp vec3 vsEndPoint = vsDirection * rayLength + vsOrigin;

    // Project into screen space
    highp vec4 H0 = mulMat4x4Float3(uvFromViewMatrix, vsOrigin);
    highp vec4 H1 = mulMat4x4Float3(uvFromViewMatrix, vsEndPoint);

    // There are a lot of divisions by w that can be turned into multiplications at some minor
    // precision loss...and we need to interpolate these 1/w values anyway.
    //
    // Because the caller was required to clip to the near plane, this homogeneous division
    // (projecting from 4D to 2D) is guaranteed to succeed.
    highp float k0 = 1.0 / H0.w;
    highp float k1 = 1.0 / H1.w;

    // Switch the original points to values that interpolate linearly in 2D
    highp vec3 Q0 = vsOrigin * k0;
    highp vec3 Q1 = vsEndPoint * k1;

    // Screen-space endpoints
    highp vec2 P0 = H0.xy * k0;
    highp vec2 P1 = H1.xy * k1;

    if (hiZ) {
        highp vec3 S0 = vec3(P0, H0.z * k0);
        highp vec3 S1 = vec3(P1, H1.z * k1);
        return traceHiZ(vsZBuffer, S0, S1 - S0, Q0, Q1, k0, k1, vsZThickness,
                maxHiZLevel, int(maxSteps), vsHitPoint, hitConfidence);
    }

    return traceLinear(vsZBuffer, P0, P1, Q0, Q1, k0, k1, vsOrigin.z, vsZThickness, stride,
            jitterFraction, maxSteps, vsHitPoint);
}

highp mat4 scaleMatrix(const highp float x, const highp float y) {
    mat4 m = mat4(1.0);
    m[0].x = x;
    m[1].y = y;
    m[2].z = 1.0;
    m[3].w = 1.0;
    return m;
}

/**
 * Evaluates screen-space reflections, returning a color if there's a hit.
 * wsRayDirection is the desired reflected vector.
 *
 * The returned color's alpha is set to a value between [0, 1] representing the "opacity" of the
 * reflection. 1.0 is full screen-space reflection. Values < 1.0 should be blended with the
 * scene's IBL.
 *
 * If there is no hit, the return value is vec4(0).
 */
vec4 evaluateScreenSpaceReflections(const highp vec3 wsRayDirection) {
    vec4 Fr = vec4(0.0);
    int flags = frameUniforms.ssrFlags;
    bool snapOrigin = (flags & SSR_FLAG_SNAP_ORIGIN) != 0;
    bool hiZ = (flags & SSR_FLAG_HIZ) != 0;

    // the view matrix is guaranteed to be a rigid transform
    highp vec3 vsDirection = mulMat3x3Float3(getViewFromWorldMatrix(), wsRayDirection);
    // Rays pointing straight toward the camera fade to zero below.
    if (!CONFIG_DEBUG_SSR_TRACE_STATUS && vsDirection.z >= 0.999) {
        return Fr;
    }

    highp vec2 res = vec2(textureSize(sampler0_structure, 0).xy);
    highp mat4 uvFromViewMatrix =
        scaleMatrix(res.x, res.y) *
        frameUniforms.ssrUvFromViewMatrix;

    highp vec3 vsPos = mulMat4x4Float3(getViewFromWorldMatrix(), shading_position).xyz;
    if (snapOrigin) {
        // When tracing against a conservatively downsampled or unjittered (TAA) depth buffer,
        // lift the origin along the view ray to the starting texel's nearest depth so flat
        // surfaces do not start behind the conservative envelope and self-intersect immediately.
        highp vec4 hs = mulMat4x4Float3(uvFromViewMatrix, vsPos);
        if (hs.w > 0.0) {
            highp ivec2 coord = clamp(ivec2(floor(hs.xy / hs.w)), ivec2(0), ivec2(res) - 1);
            highp float d = texelFetch(sampler0_structure, coord, 0).r;
            if (d > 0.0) {
                highp float sceneZ = linearizeDepth(d);
                // A larger gap means that the texel's depth comes from another object in front.
                const float maxRelativeLift = 0.1;
                if (sceneZ > vsPos.z && sceneZ - vsPos.z < maxRelativeLift * -vsPos.z) {
                    if (isPerspectiveProjection()) {
                        vsPos *= sceneZ / vsPos.z;
                    } else {
                        vsPos.z = sceneZ;
                    }
                }
            }
        }
    }
    highp vec3 vsOrigin = vsPos + frameUniforms.ssrBias * vsDirection;

    float vsZThickness = frameUniforms.ssrThickness;
    highp float nearPlaneZ = -frameUniforms.nearOverFarMinusNear / frameUniforms.oneOverFarMinusNear;
    float stride = frameUniforms.ssrStride;

    float jitterFraction = 0.0;
    if (!hiZ) {
        highp vec2 fragCoord = gl_FragCoord.xy;
        fragCoord += vec2(frameUniforms.temporalNoise); // 0 when TAA is not used
        jitterFraction = interleavedGradientNoise(fragCoord);
    }

    float maxRayTraceDistance = frameUniforms.ssrDistance;
    highp float maxSteps = hiZ ? float(frameUniforms.ssrHiZMaxSteps) : max(res.x, res.y);

    highp vec3 vsHitPoint;
    float hitConfidence;
    int status = traceScreenSpaceRay(vsOrigin, vsDirection, uvFromViewMatrix, sampler0_structure,
            vsZThickness, nearPlaneZ, stride, jitterFraction, maxSteps, maxRayTraceDistance,
            hiZ, frameUniforms.ssrHiZMaxLevel, vsHitPoint, hitConfidence);
    if (CONFIG_DEBUG_SSR_TRACE_STATUS) {
        return getSsrTraceStatusColor(status);
    }
    if (status == SSR_HIT) {
        highp vec4 reprojected = mulMat4x4Float3(frameUniforms.ssrReprojection, vsHitPoint);
        if (reprojected.w > 0.0) {
            reprojected.xy *= (1.0 / reprojected.w);

            // Compute the screen-space reflection's contribution.

            // TODO: parameterize fadeRate.
            const float fadeRateEdge = 12.0;
            const float fadeRateDistance = 4.0;

            // Fade the reflections out near the edges.
            vec2 edgeFactor = max(
                    fadeRateEdge * abs(reprojected.xy - 0.5) - (fadeRateEdge * 0.5 - 1.0), 0.0);
            float fade = saturate(1.0 - dot(edgeFactor, edgeFactor));

            // Fade the reflections out near maxRayTraceDistance.
            float t = distance(vsOrigin, vsHitPoint) / maxRayTraceDistance;
            fade *= saturate(fadeRateDistance - fadeRateDistance * t);

            // Fade when pointing towards the camera (likely to hit a backface)
            // note: vsDirection.z is the cos(vsDirection, view)
            fade *= (1.0 - max(0.0, vsDirection.z));
            fade *= hitConfidence;

            if (fade > 0.0) {
                vec3 sampleColor = textureLod(sampler0_ssr, reprojected.xy, 0.0).rgb;
                // Rejects NaN and Inf. isnan() and isinf() don't exist in WGSL.
                if (all(lessThanEqual(sampleColor, vec3(MEDIUMP_FLT_MAX)))) {
                    sampleColor = max(sampleColor, vec3(0.0));
                    // we output a premultiplied alpha color because this is going to be mipmapped
                    Fr = vec4(sampleColor * fade, fade);
                }
            }
        }
    }
    return Fr;
}

#endif // MATERIAL_HAS_REFLECTIONS
