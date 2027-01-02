// This file is part of the Caelum project.
// It is subject to the license terms in the LICENSE file found in the top-level directory
// of this distribution.

// Ported from CaelumGroundFog.cg and DepthComposer.cg

// (exp(x) - 1) / x, which is 1 at x = 0
float expdiv(float x)
{
    if (abs(x) < 0.0001)
        return 1.0;
    return (exp(x) - 1.0) / x;
}

// Fog through a layer whose density drops exponentially with height; plain exp fog when verticalDecay is 0
float ExpGroundFog(float dist, float h1, float h2, float density, float verticalDecay, float baseLevel)
{
    float deltaH = h2 - h1;
    return 1.0 - exp(-density * dist * exp(verticalDecay * (baseLevel - h1)) * expdiv(-verticalDecay * deltaH));
}

// ExpGroundFog with h2 at positive infinity
float ExpGroundFogInf(float invSinView, float h1, float density, float verticalDecay, float baseLevel)
{
    return 1.0 - exp(-density * invSinView * exp(verticalDecay * (baseLevel - h1)) * (1.0 / verticalDecay));
}
