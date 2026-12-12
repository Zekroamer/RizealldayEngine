// Shared physical atmosphere helpers (Hillaire 2020 style LUTs: transmittance, multi-scattering, sky-view, aerial perspective).
// All planetary distances are in kilometres.

static const float kSkyPi = 3.14159265359f;
static const float kBottomRadiusKm = 6360.0f;
static const float kTopRadiusKm = 6460.0f;
static const float kRayleighScaleHeightKm = 8.0f;
static const float kMieScaleHeightKm = 1.2f;
static const float kMiePhaseG = 0.8f;

// Calibrated solar irradiance for exposure = 1.0 (blue zenith at noon, warm orange horizon at sunset, HDR sun disk)
static const float kSunIrradiance = 2.6f;

// Base scattering / absorption coefficients (km^-1 at sea level)
static const float3 kRayleighScatteringBase = float3(5.802e-3f, 13.558e-3f, 33.1e-3f);
static const float kMieScatteringBase = 3.996e-3f;
static const float kMieAbsorptionBase = 4.40e-3f;
static const float3 kOzoneAbsorptionBase = float3(0.650e-3f, 1.881e-3f, 0.085e-3f);

float SafeSqrt(float x)
{
    return sqrt(max(x, 0.0f));
}

// Nearest positive intersection of ray (ro + t * rd) with sphere centered at origin of radius `rad`. Returns -1 if none.
float RaySphereIntersectNearest(float3 ro, float3 rd, float rad)
{
    float b = dot(ro, rd);
    float c = dot(ro, ro) - rad * rad;
    float disc = b * b - c;
    if (disc < 0.0f) return -1.0f;
    float s = sqrt(disc);
    float t0 = -b - s;
    float t1 = -b + s;
    if (t0 >= 0.0f) return t0;
    if (t1 >= 0.0f) return t1;
    return -1.0f;
}

void SampleAtmosphereMedium(
    float altitudeKm,
    float rayleighStrength,
    float mieStrength,
    out float3 rayleighScattering,
    out float3 mieScattering,
    out float3 extinction)
{
    float h = max(altitudeKm, 0.0f);
    float rayleighDensity = exp(-h / kRayleighScaleHeightKm);
    float mieDensity = exp(-h / kMieScaleHeightKm);
    float ozoneDensity = max(0.0f, 1.0f - abs(h - 25.0f) / 15.0f);

    rayleighScattering = kRayleighScatteringBase * max(rayleighStrength, 0.0f) * rayleighDensity;
    mieScattering = (kMieScatteringBase * max(mieStrength, 0.0f) * mieDensity).xxx;
    float3 mieAbsorption = (kMieAbsorptionBase * max(mieStrength, 0.0f) * mieDensity).xxx;
    float3 ozoneAbsorption = kOzoneAbsorptionBase * ozoneDensity;

    extinction = rayleighScattering + mieScattering + mieAbsorption + ozoneAbsorption;
}

float RayleighPhase(float cosTheta)
{
    return (3.0f / (16.0f * kSkyPi)) * (1.0f + cosTheta * cosTheta);
}

float MiePhase(float cosTheta, float g)
{
    float g2 = g * g;
    float num = 3.0f * (1.0f - g2) * (1.0f + cosTheta * cosTheta);
    float denom = 8.0f * kSkyPi * (2.0f + g2) * pow(max(1.0f + g2 - 2.0f * g * cosTheta, 1e-4f), 1.5f);
    return num / denom;
}

// Bruneton / Hillaire smooth transmittance LUT mapping
float2 TransmittanceParamsToUv(float r, float mu)
{
    float H = SafeSqrt(kTopRadiusKm * kTopRadiusKm - kBottomRadiusKm * kBottomRadiusKm);
    float rho = SafeSqrt(r * r - kBottomRadiusKm * kBottomRadiusKm);
    float disc = r * r * (mu * mu - 1.0f) + kTopRadiusKm * kTopRadiusKm;
    float d = max(0.0f, -r * mu + SafeSqrt(disc));
    float dMin = kTopRadiusKm - r;
    float dMax = rho + H;
    float u = saturate((d - dMin) / max(dMax - dMin, 1e-5f));
    float v = saturate(rho / max(H, 1e-5f));
    return float2(u, v);
}

void UvToTransmittanceParams(float2 uv, out float r, out float mu)
{
    float H = SafeSqrt(kTopRadiusKm * kTopRadiusKm - kBottomRadiusKm * kBottomRadiusKm);
    float rho = H * uv.y;
    r = sqrt(rho * rho + kBottomRadiusKm * kBottomRadiusKm);
    float dMin = kTopRadiusKm - r;
    float dMax = rho + H;
    float d = dMin + uv.x * (dMax - dMin);
    mu = (d == 0.0f) ? 1.0f : (H * H - rho * rho - d * d) / (2.0f * r * d);
    mu = clamp(mu, -1.0f, 1.0f);
}

// Sky-view LUT mapping: azimuth around world Y, non-linear elevation concentrated at the horizon
float2 SkyViewDirToUv(float3 dir)
{
    float azimuth = atan2(dir.z, dir.x); // [-pi, pi]
    float u = azimuth / (2.0f * kSkyPi) + 0.5f;
    float lat = asin(clamp(dir.y, -1.0f, 1.0f)); // [-pi/2, pi/2]
    float s = (lat >= 0.0f) ? 1.0f : -1.0f;
    float v = 0.5f + 0.5f * s * sqrt(abs(lat) / (0.5f * kSkyPi));
    return float2(frac(u), saturate(v));
}

float3 SkyViewUvToDir(float2 uv)
{
    float azimuth = (uv.x - 0.5f) * (2.0f * kSkyPi);
    float l = (uv.y - 0.5f) * 2.0f; // [-1, 1]
    float s = (l >= 0.0f) ? 1.0f : -1.0f;
    float lat = s * l * l * (0.5f * kSkyPi);
    float cosLat = cos(lat);
    return normalize(float3(cos(azimuth) * cosLat, sin(lat), sin(azimuth) * cosLat));
}

float3 SampleTransmittance(Texture2D<float4> transLut, SamplerState samp, float r, float mu)
{
    float2 uv = TransmittanceParamsToUv(clamp(r, kBottomRadiusKm, kTopRadiusKm), clamp(mu, -1.0f, 1.0f));
    return transLut.SampleLevel(samp, uv, 0.0f).rgb;
}

float3 SampleMultiScatter(Texture2D<float4> msLut, SamplerState samp, float altitudeKm, float sunCosZenith)
{
    float u = saturate(sunCosZenith * 0.5f + 0.5f);
    float v = saturate(altitudeKm / (kTopRadiusKm - kBottomRadiusKm));
    return msLut.SampleLevel(samp, float2(u, v), 0.0f).rgb;
}
