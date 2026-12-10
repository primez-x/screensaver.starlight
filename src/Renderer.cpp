#include "Renderer.h"
#include "Baked.h"
#include "Shaders.h"
#include <GLES3/gl3.h>
#include <zlib.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <tuple>
namespace starlight
{
namespace
{
constexpr int SceneLines = 1080;                 // the scene target has at most this many lines
constexpr int BendCount = 512, ImageCount = 1024, PhaseHalf = 256, BoundsCount = 128;
constexpr int LightGrid = 32, CloudDiv = 4;      // 32^3 Pleiades irradiance grid (128 KB RGBA8); 1/4-scale cloud march
constexpr int MeterSize = 32;                    // power of two: smallest mipmap level holds the exact mean
constexpr float DiskScale = 1.102f;              // disk light scale: the far view equals the disk maps of version 2.0.0
// Largest light of one star before the hole bends that light. A star that the route passes must not flash; the members
// of the star cluster are the sight of a stop and stand close to the camera there.
constexpr float StarCap = 70, ClusterCap = 900;
// The look of the nebula: light gain, dust strength, and march steps (emission and extinction live in nebula_bricks.bin).
constexpr float NebulaGain = 0.62f, NebulaDust = 16, NebulaSteps = 48;
// The look of the dust of the star cluster: light gain, march steps, and colour of reflected starlight.
constexpr float DustGain = 3.2f, DustSteps = 28;
constexpr float DustShine[3] = {0.26f, 0.46f, 1.0f};
static_assert(sizeof(Lamp) == 4 * sizeof(float), "the lamps go to the dust shader as rows of four numbers");
// The look of the galaxy model: light gain (the band of the model then equals the sky map at the place of the Sun),
// dust strength, height of the star layer in kiloparsecs, march steps of a flat ray, height levels of a steep ray.
constexpr float GalaxyGain = 0.0018f, GalaxyDust = 1, GalaxyHeight = 0.11f, GalaxySteps = 112, GalaxyLevels = 20;
static_assert(sizeof(Point) == 8 * sizeof(float), "the file of the far galaxies holds rows in the layout of Point");
// A cloud march takes few steps and shifts the steps from pixel to pixel. Without a blur that shift shows as a weave
// in the cloud. Sigma of the blur in pixels of the 1/3-scale cloud target.
constexpr float CloudBlur = 0.60f;
// The look of the red supergiant: a few huge convection cells, a soft dark limb, gas that streams away.
// Cell scale, heat contrast and lane width; darkening and reddening of the limb; light of the cell centres and of
// the lanes; outer gas (gain, fall with distance, streamer contrast, width of the soft limb) and the tint of that gas.
constexpr float GiantScale = 1.1f, GiantContrast = 1.15f, GiantLane = 0.42f, GiantLimb[2] = {0.86f, 0.7f}, GiantGain = 14;
constexpr float GiantHot[3] = {1.0f, 0.56f, 0.20f}, GiantCool[3] = {0.50f, 0.085f, 0.02f}, GiantOuter[4] = {0.05f, 3.2f, 0.9f, 0.035f};
constexpr float GiantTint[3] = {1.0f, 0.34f, 0.12f};
constexpr float GiantReach = 10;                 // radii from the centre beyond which the outer gas shows as black
constexpr float Pi = 3.14159265f;
// Glow of bright light: four blurred copies of the scene. Target size divisor, blur sigma in 1080p pixels, weight.
struct GlowLevel { int scale; float sigma, weight; };
constexpr GlowLevel Glow[4] = {{4, 3.7f, 0.10f}, {8, 15.75f, 0.05f}, {16, 52.5f, 0.03f}, {32, 147.0f, 0.012f}};
constexpr int SkyMeshCols = 128, SkyMeshRows = 48, DiskMeshCols = 192, DiskMeshRows = 64;

void Bind(int location, int unit, GLenum target, unsigned texture)
{
  glActiveTexture(GL_TEXTURE0 + unit);
  glBindTexture(target, texture);
  glUniform1i(location, unit);
}
}

// Uniform locations resolve once per program; the driver lookup is a string search.
int Renderer::At(unsigned program, const char* name)
{
  const auto [entry, added] = m_uniforms.try_emplace({program, name}, 0);
  if (added) entry->second = glGetUniformLocation(program, name);
  return entry->second;
}

// Appends the glyph quads of `text`. align: -1 starts at x, 0 centres on x, 1 ends at x.
void Renderer::Text(std::vector<float>& quads, const std::string& text, int set, float x, float top, float boxHeight, float tracking, int align)
{
  const auto find = [set](char character) -> const baked::Glyph*
  {
    for (const baked::Glyph& glyph : baked::Glyphs)
      if (glyph.set == set && glyph.character == character) return &glyph;
    return nullptr;
  };
  float width = -tracking;
  for (char character : text)
    if (const baked::Glyph* glyph = find(character)) width += glyph->advance + tracking;
  float pen = align < 0 ? x : align > 0 ? x - width : x - width / 2;
  for (char character : text)
  {
    const baked::Glyph* glyph = find(character);
    if (!glyph) continue;
    const float w = glyph->width / baked::GlyphScale, h = glyph->height / baked::GlyphScale;
    const float left = pen - baked::GlyphPad, y = top + (boxHeight - h) / 2;
    const float u0 = static_cast<float>(glyph->x) / baked::AtlasWidth, u1 = static_cast<float>(glyph->x + glyph->width) / baked::AtlasWidth;
    const float v0 = static_cast<float>(glyph->y) / baked::AtlasHeight, v1 = static_cast<float>(glyph->y + glyph->height) / baked::AtlasHeight;
    quads.insert(quads.end(), {left, y, u0, v0, left + w, y, u1, v0, left, y + h, u0, v1,
                               left + w, y, u1, v0, left + w, y + h, u1, v1, left, y + h, u0, v1});
    pen += glyph->advance + tracking;
  }
}

bool Renderer::Load(const std::string& path, unsigned expect[3], std::vector<unsigned char>& data, size_t bytes)
{
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  if (!file)
  {
    m_error = "invalid data file " + path;
    return false;
  }
  const std::streamoff total = file.tellg();
  if (total < 20)
  {
    m_error = "invalid data file " + path;
    return false;
  }
  file.seekg(0, std::ios::beg);
  unsigned header[5] = {};
  if (!file.read(reinterpret_cast<char*>(header), sizeof(header)) || header[0] != baked::Magic
      || std::memcmp(header + 1, expect, 3 * sizeof(unsigned)) != 0)
  {
    m_error = "invalid data file " + path;
    return false;
  }
  const unsigned flags = header[4];
  const size_t payloadBytes = static_cast<size_t>(total - 20);
  data.resize(bytes);
  if ((flags & 1u) == 0)
  {
    if (flags != 0 || payloadBytes != bytes || !file.read(reinterpret_cast<char*>(data.data()), bytes))
    {
      m_error = "invalid data file " + path;
      return false;
    }
    return true;
  }
  if (flags != 1u && flags != 3u)
  {
    m_error = "invalid data file " + path;
    return false;
  }
  std::vector<unsigned char> compressed(payloadBytes);
  if (!file.read(reinterpret_cast<char*>(compressed.data()), payloadBytes))
  {
    m_error = "invalid data file " + path;
    return false;
  }
  uLongf destLen = static_cast<uLongf>(bytes);
  if (uncompress(data.data(), &destLen, compressed.data(), static_cast<uLong>(payloadBytes)) != Z_OK || destLen != bytes)
  {
    m_error = "invalid compressed data " + path;
    return false;
  }
  if (flags & 2u)
  {
    const size_t bpp = expect[2];
    const size_t stride = static_cast<size_t>(expect[0]) * bpp;
    if (bpp == 0 || stride == 0 || bytes % stride != 0)
    {
      m_error = "invalid filtered data " + path;
      return false;
    }
    const size_t rows = bytes / stride;
    for (size_t row = 0; row < rows; ++row)
    {
      unsigned char* cur = data.data() + row * stride;
      const unsigned char* prev = row > 0 ? cur - stride : nullptr;
      for (size_t i = 0; i < stride; ++i)
      {
        const int left = i >= bpp ? cur[i - bpp] : 0;
        const int up = prev ? prev[i] : 0;
        const int ul = (prev && i >= bpp) ? prev[i - bpp] : 0;
        const int p = left + up - ul;
        const int pa = std::abs(p - left), pb = std::abs(p - up), pc = std::abs(p - ul);
        const int pred = (pa <= pb && pa <= pc) ? left : (pb <= pc ? up : ul);
        cur[i] = static_cast<unsigned char>((cur[i] + pred) & 0xFF);
      }
    }
  }
  return true;
}

unsigned Renderer::Program(const char* vertex, const char* fragment)
{
  const unsigned program = glCreateProgram();
  for (const auto& [type, source] : {std::pair{GL_VERTEX_SHADER, vertex}, std::pair{GL_FRAGMENT_SHADER, fragment}})
  {
    const unsigned shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
      char log[1024] = {};
      glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
      m_error = std::string("shader: ") + log;
    }
    glAttachShader(program, shader);
    glDeleteShader(shader);
  }
  glLinkProgram(program);
  GLint ok = 0;
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  if (!ok && m_error.empty()) m_error = "shader program did not link";
  return program;
}

unsigned Renderer::Texture2D(int internal, int width, int height, unsigned format, unsigned type, const void* data, bool mips, bool repeat)
{
  unsigned texture = 0;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_2D, texture);
  glTexImage2D(GL_TEXTURE_2D, 0, internal, width, height, 0, format, type, data);
  // The boxes do not filter 32-bit float textures: the shaders blend the entries of those tables.
  const bool filtered = type != GL_FLOAT;
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : filtered ? GL_LINEAR : GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filtered ? GL_LINEAR : GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  if (mips) glGenerateMipmap(GL_TEXTURE_2D);
  return texture;
}

// A float colour target of the given size. `mips` adds the smaller levels. False: the GPU cannot draw into that format.
bool Renderer::Float(Target& target, int width, int height, bool mips, TargetFormat targetFormat)
{
  if (!target.texture)
  {
    glGenTextures(1, &target.texture);
    glGenFramebuffers(1, &target.buffer);
  }
  const auto alloc = [&](int internal, unsigned format, unsigned type)
  {
    glBindTexture(GL_TEXTURE_2D, target.texture);
    glTexImage2D(GL_TEXTURE_2D, 0, internal, width, height, 0, format, type, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (mips) glGenerateMipmap(GL_TEXTURE_2D);
    glBindFramebuffer(GL_FRAMEBUFFER, target.buffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target.texture, 0);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  };
  target.width = width, target.height = height;
  if (targetFormat == TargetFormat::R16f && alloc(GL_R16F, GL_RED, GL_HALF_FLOAT)) return true;
  if (targetFormat == TargetFormat::R11f && alloc(GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV)) return true;
  return alloc(GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT);
}

// Separable Gaussian pass using exact hardware-bilinear paired taps (matches the 33-tap kernel without shader exp()).
void Renderer::Blur(float stepX, float stepY, float sigma, float level)
{
  const float inv2s2 = 0.5f / std::max(sigma * sigma, 1e-6f);
  float w[17];
  double total = 1.0;
  w[0] = 1.0f;
  for (int k = 1; k <= 16; ++k)
  {
    w[k] = std::exp(-static_cast<float>(k * k) * inv2s2);
    total += 2.0 * w[k];
  }
  const float invTotal = static_cast<float>(1.0 / total);
  float taps[16] = {};
  int pairs = 0;
  for (int p = 0; p < 8; ++p)
  {
    const float w1 = w[2 * p + 1] * invTotal, w2 = w[2 * p + 2] * invTotal;
    const float sum = w1 + w2;
    if (sum < 2e-4f) break;
    taps[pairs * 2] = ((2 * p + 1) * w1 + (2 * p + 2) * w2) / sum;
    taps[pairs * 2 + 1] = sum;
    ++pairs;
  }
  // Renormalize remaining taps so total weight stays exact 1.0 when tiny tails are trimmed.
  float kept = w[0] * invTotal;
  for (int p = 0; p < pairs; ++p) kept += 2.0f * taps[p * 2 + 1];
  const float renorm = 1.0f / kept;
  for (int p = 0; p < pairs; ++p) taps[p * 2 + 1] *= renorm;
  glUniform4f(At(m_blur, "uBlur"), stepX, stepY, w[0] * invTotal * renorm, level);
  glUniform2fv(At(m_blur, "uTaps"), 8, taps);
  glUniform1i(At(m_blur, "uPairs"), pairs);
  Quad();
}

void Renderer::DrawClock(const Frame& frame, const Settings& settings, const ClockText& clock, bool blackSeam)
{
  if (clock.hours.empty()) return;
  const std::string key = clock.hours + ":" + clock.minutes + "/" + std::to_string(clock.month) + "/" + clock.day;
  if (key != m_clockKey)
  {
    std::vector<float> digits, colon, date;
    Text(digits, clock.hours, 0, 132, 0, 120, 0, 1);
    Text(digits, clock.minutes, 0, 160, 0, 120, 0, -1);
    Text(colon, ":", 0, 146, 0, 120, 0, 0);
    if (clock.month >= 1 && clock.month <= 12) Text(date, baked::Months[clock.month - 1], 1, 138, 116, 40, 7.48f, 1);
    Text(date, clock.day, 1, 154, 116, 40, 7.48f, -1);
    std::vector<float> merged;
    merged.reserve(digits.size() + colon.size() + date.size());
    const std::vector<float>* parts[3] = {&digits, &colon, &date};
    for (int i = 0; i < 3; ++i)
    {
      m_clockStarts[i] = static_cast<int>(merged.size() / 4);
      m_clockCounts[i] = static_cast<int>(parts[i]->size() / 4);
      merged.insert(merged.end(), parts[i]->begin(), parts[i]->end());
    }
    glBindBuffer(GL_ARRAY_BUFFER, m_textBuffer);
    glBufferData(GL_ARRAY_BUFFER, merged.size() * sizeof(float), merged.data(), GL_STATIC_DRAW);
    m_clockKey = key;
  }
  // Premultiplied adaptive dark halo behind glyphs (invisible on black space) + subtle theme_accent tint on date/colon.
  float acc[3];
  for (int i = 0; i < 3; ++i) acc[i] = std::pow(std::clamp(settings.accent[i], 0.0f, 1.0f), 1.0f / 2.2f);
  const float luma = 0.2126f * acc[0] + 0.7152f * acc[1] + 0.0722f * acc[2];
  const float lift = luma < 0.55f ? (0.55f - luma) / std::max(1.0f - luma, 0.01f) : 0.0f;
  float dateRgb[3], digitRgb[3];
  for (int i = 0; i < 3; ++i)
  {
    const float lifted = acc[i] + (0.96f - acc[i]) * lift;
    dateRgb[i] = lifted * 0.78f + 0.96f * 0.22f;
    digitRgb[i] = 0.96f * 0.82f + lifted * 0.18f;
  }
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glUseProgram(m_glyph);
  glUniform2f(At(m_glyph, "uOffset"), frame.clockX, frame.clockY);
  Bind(At(m_glyph, "uAtlas"), 0, GL_TEXTURE_2D, m_atlas);
  Bind(At(m_glyph, "uScene"), 1, GL_TEXTURE_2D, m_glow[1][1].texture);
  glBindBuffer(GL_ARRAY_BUFFER, m_textBuffer);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
  struct Run { float alpha, ceiling; const float* rgb; };
  const Run runs[3] = {{0.34f, 0.86f, digitRgb}, {0.24f, 0.65f, dateRgb}, {0.28f, 0.78f, dateRgb}};
  for (int i = 0; i < 3; ++i)
  {
    if (m_clockCounts[i] <= 0) continue;
    glUniform4f(At(m_glyph, "uColour"), runs[i].rgb[0], runs[i].rgb[1], runs[i].rgb[2], runs[i].alpha * frame.clockFade);
    glUniform3f(At(m_glyph, "uAdapt"), blackSeam ? 0.0f : m_exposure, frame.clockFade, runs[i].ceiling);
    glDrawArrays(GL_TRIANGLES, m_clockStarts[i], m_clockCounts[i]);
  }
}

bool Renderer::Init(const std::string& dataFolder)
{
  Release();
  m_error.clear();
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_screen);
  std::vector<unsigned char> stars, sky, noise, geo, atlas, planet, rings, moon, clouds, nebInd, nebBricks, cluInd, cluBricks, map, far;
  unsigned starHeader[3] = {baked::Stars, baked::StarStride, 0}, skyHeader[3] = {baked::Face, baked::Face, 3};
  unsigned noiseHeader[3] = {baked::NoiseWidth, baked::NoiseHeight, 1}, geoHeader[3] = {baked::GeoWidth, baked::GeoHeight, 2};
  unsigned atlasHeader[3] = {baked::AtlasWidth, baked::AtlasHeight, baked::AtlasChannels};
  unsigned planetHeader[3] = {baked::PlanetWidth, baked::PlanetHeight, 3}, ringHeader[3] = {baked::RingCount, 1, 4};
  unsigned moonHeader[3] = {baked::MoonWidth, baked::MoonHeight, 3};
  unsigned cloudHeader[3] = {baked::CloudSize, baked::CloudSize, 3}, indHeader[3] = {baked::BrickGrid, baked::BrickGrid, 4};
  unsigned nebBrickHeader[3] = {static_cast<unsigned>(baked::NebulaAtlas[0]), static_cast<unsigned>(baked::NebulaAtlas[1] * baked::NebulaAtlas[2]), 4};
  unsigned cluBrickHeader[3] = {static_cast<unsigned>(baked::ClusterAtlas[0]), static_cast<unsigned>(baked::ClusterAtlas[1] * baked::ClusterAtlas[2]), 1};
  unsigned mapHeader[3] = {baked::GalaxyMap, baked::GalaxyMap, 3}, farHeader[3] = {baked::FarGalaxies, 8, 0};
  const size_t cloudCells = static_cast<size_t>(baked::CloudSize) * baked::CloudSize * baked::CloudSize;
  const size_t indBytes = static_cast<size_t>(baked::BrickGrid) * baked::BrickGrid * baked::BrickGrid * 4;
  const size_t nebBrickBytes = static_cast<size_t>(baked::NebulaAtlas[0]) * baked::NebulaAtlas[1] * baked::NebulaAtlas[2] * 4;
  const size_t cluBrickBytes = static_cast<size_t>(baked::ClusterAtlas[0]) * baked::ClusterAtlas[1] * baked::ClusterAtlas[2];
  if (!Load(dataFolder + "stars.bin", starHeader, stars, static_cast<size_t>(baked::Stars) * baked::StarStride)
      || !Load(dataFolder + "sky.bin", skyHeader, sky, static_cast<size_t>(6) * baked::Face * baked::Face * 3)
      || !Load(dataFolder + "noise.bin", noiseHeader, noise, static_cast<size_t>(baked::NoiseWidth) * baked::NoiseHeight)
      || !Load(dataFolder + "geodesic.bin", geoHeader, geo, static_cast<size_t>(baked::GeoWidth) * baked::GeoHeight * 2)
      || !Load(dataFolder + "glyphs.bin", atlasHeader, atlas, static_cast<size_t>(baked::AtlasWidth) * baked::AtlasHeight * baked::AtlasChannels)
      || !Load(dataFolder + "planet.bin", planetHeader, planet, static_cast<size_t>(baked::PlanetWidth) * baked::PlanetHeight * 3)
      || !Load(dataFolder + "rings.bin", ringHeader, rings, static_cast<size_t>(baked::RingCount) * 4)
      || !Load(dataFolder + "moon.bin", moonHeader, moon, static_cast<size_t>(baked::MoonWidth) * baked::MoonHeight * 3)
      || !Load(dataFolder + "clouds.bin", cloudHeader, clouds, cloudCells * 3)
      || !Load(dataFolder + "nebula_ind.bin", indHeader, nebInd, indBytes)
      || !Load(dataFolder + "nebula_bricks.bin", nebBrickHeader, nebBricks, nebBrickBytes)
      || !Load(dataFolder + "cluster_ind.bin", indHeader, cluInd, indBytes)
      || !Load(dataFolder + "cluster_bricks.bin", cluBrickHeader, cluBricks, cluBrickBytes)
      || !Load(dataFolder + "galaxy.bin", mapHeader, map, static_cast<size_t>(baked::GalaxyMap) * baked::GalaxyMap * 3)
      || !Load(dataFolder + "galaxies.bin", farHeader, far, static_cast<size_t>(baked::FarGalaxies) * sizeof(Point)))
    return false;
  m_sky = Program(shader::ScreenVert, shader::LensSkyFrag);
  m_skyMesh = Program(shader::LensSkyMeshVert, shader::LensSkyMeshFrag);
  m_skyPlain = Program(shader::ScreenVert, shader::SkyPlainFrag);
  m_field = Program(shader::FieldVert, shader::PointsFrag);
  m_fieldPlain = Program(shader::FieldPlainVert, shader::PointsFrag);
  m_points = Program(shader::PointsVert, shader::PointsFrag);
  m_diskBand = Program(shader::DiskBandVert, shader::LensDiskFrag);
  m_diskMesh = Program(shader::DiskMeshVert, shader::DiskMeshFrag);
  m_disk = Program(shader::ScreenVert, shader::LensDiskFrag);
  m_beam = Program(shader::ScreenVert, shader::BeamFrag);
  m_globe = Program(shader::ScreenVert, shader::PlanetFrag);
  m_nebula = Program(shader::ScreenVert, shader::NebulaFrag);
  m_dust = Program(shader::ScreenVert, shader::DustFrag);
  m_galaxy = Program(shader::ScreenVert, shader::GalaxyFrag);
  m_galaxyReproj = Program(shader::ScreenVert, shader::GalaxyReprojFrag);
  m_copy = Program(shader::ScreenVert, shader::CopyFrag);
  m_down4 = Program(shader::ScreenVert, shader::Downsample4Frag);
  m_sun = Program(shader::ScreenVert, shader::SunFrag);
  m_blur = Program(shader::ScreenVert, shader::BlurFrag);
  m_glowSum = Program(shader::ScreenVert, shader::GlowSumFrag);
  m_tone = Program(shader::ScreenVert, shader::ToneFrag);
  m_pack = Program(shader::ScreenVert, shader::PackFrag);
  m_glyph = Program(shader::GlyphVert, shader::GlyphFrag);
  const float quad[] = {-1, -1, 1, -1, -1, 1, 1, 1};
  unsigned buffers[13];
  glGenBuffers(13, buffers);
  m_quadBuffer = buffers[0], m_starBuffer = buffers[1], m_bodyBuffer = buffers[2], m_textBuffer = buffers[3];
  m_reads[0] = buffers[4], m_reads[1] = buffers[5], m_farBuffer = buffers[6];
  m_skyMeshVbo = buffers[7], m_skyMeshIbo = buffers[8];
  m_diskMeshVbo = buffers[9], m_diskMeshIbo = buffers[10];
  m_diskBandVbo = buffers[11], m_diskBandIbo = buffers[12];
  glBindBuffer(GL_ARRAY_BUFFER, m_quadBuffer);
  glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
  {
    const auto buildGrid = [](int cols, int rows, unsigned vbo, unsigned ibo) -> int
    {
      std::vector<float> verts;
      verts.reserve(static_cast<size_t>(cols + 1) * (rows + 1) * 2);
      for (int r = 0; r <= rows; ++r)
      {
        const float v = static_cast<float>(r) / rows;
        for (int c = 0; c <= cols; ++c)
        {
          verts.push_back(static_cast<float>(c) / cols);
          verts.push_back(v);
        }
      }
      std::vector<unsigned short> idx;
      idx.reserve(static_cast<size_t>(cols) * rows * 6);
      const int stride = cols + 1;
      for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
        {
          const unsigned short a = static_cast<unsigned short>(r * stride + c);
          const unsigned short b = static_cast<unsigned short>(a + 1);
          const unsigned short d = static_cast<unsigned short>(a + stride);
          const unsigned short e = static_cast<unsigned short>(d + 1);
          idx.insert(idx.end(), {a, b, d, b, e, d});
        }
      glBindBuffer(GL_ARRAY_BUFFER, vbo);
      glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(float), verts.data(), GL_STATIC_DRAW);
      glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
      glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(unsigned short), idx.data(), GL_STATIC_DRAW);
      return static_cast<int>(idx.size());
    };
    m_skyMeshIndices = buildGrid(SkyMeshCols, SkyMeshRows, m_skyMeshVbo, m_skyMeshIbo);
    m_diskMeshIndices = buildGrid(DiskMeshCols, DiskMeshRows, m_diskMeshVbo, m_diskMeshIbo);
    // 2 narrow polar bands (k12 photon ring + k0 inner edge) for Pass 4a exact lens_disk.frag.
    std::vector<float> bVerts;
    std::vector<unsigned short> bIdx;
    const int bandStride = DiskMeshCols + 1;
    bVerts.reserve(static_cast<size_t>(2) * 2 * bandStride * 3);
    bIdx.reserve(static_cast<size_t>(2) * DiskMeshCols * 6);
    for (int band = 0; band < 2; ++band)
    {
      const unsigned short base = static_cast<unsigned short>(band * 2 * bandStride);
      for (int r = 0; r < 2; ++r)
        for (int c = 0; c <= DiskMeshCols; ++c)
        {
          bVerts.push_back(static_cast<float>(c) / DiskMeshCols);
          bVerts.push_back(static_cast<float>(r));
          bVerts.push_back(static_cast<float>(band));
        }
      for (int c = 0; c < DiskMeshCols; ++c)
      {
        const unsigned short a = static_cast<unsigned short>(base + c);
        const unsigned short b = static_cast<unsigned short>(a + 1);
        const unsigned short d = static_cast<unsigned short>(a + bandStride);
        const unsigned short e = static_cast<unsigned short>(d + 1);
        bIdx.insert(bIdx.end(), {a, b, d, b, e, d});
      }
    }
    m_diskBandIndices = static_cast<int>(bIdx.size());
    glBindBuffer(GL_ARRAY_BUFFER, m_diskBandVbo);
    glBufferData(GL_ARRAY_BUFFER, bVerts.size() * sizeof(float), bVerts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_diskBandIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, bIdx.size() * sizeof(unsigned short), bIdx.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
  }
  // Keep CPU star table for contiguous 55-tile angular sky packing into m_starBuffer (avoids Mali IDVS glDrawElements stall).
  static_assert(sizeof(RawStar) == baked::StarStride, "RawStar layout matches stars.bin");
  m_starRaw.resize(baked::Stars);
  std::memcpy(m_starRaw.data(), stars.data(), static_cast<size_t>(baked::Stars) * sizeof(RawStar));
  m_starQuiet.assign(baked::Stars, 0);
  for (int bi = 0; bi < baked::BucketCount; ++bi)
  {
    const baked::StarBucket& b = baked::StarBuckets[bi];
    for (int k = 0; k < b.quietCount; ++k) m_starQuiet[b.start + k] = 1;
  }
  m_supergiantRow = baked::Supergiant;
  m_starCacheValid = false;
  // Precompute per-bCoord geodesic eta bounds for conservative per-azimuth disk rejection in Lens().
  {
    const auto halfToFloat = [](unsigned short h) -> float
    {
      const unsigned exp = (h >> 10) & 0x1Fu, frac = h & 0x3FFu;
      if (exp == 0) return std::ldexp(static_cast<float>(frac), -24);
      if (exp == 31) return 65504.0f;
      return std::ldexp(static_cast<float>(1024 + frac), static_cast<int>(exp) - 25);
    };
    const unsigned short* gHalf = reinterpret_cast<const unsigned short*>(geo.data());
    const float uMinThresh = 1.0f / (baked::DiskOuter + 1.5f);
    const float uMaxThresh = 1.0f / (baked::DiskInner - 0.5f);
    for (int ix = 0; ix < baked::GeoWidth; ++ix)
    {
      int firstHit = -1, lastSafe = -1;
      for (int iy = 0; iy < baked::GeoHeight; ++iy)
      {
        const float u = halfToFloat(gHalf[iy * baked::GeoWidth + ix]);
        if (firstHit < 0 && u >= uMinThresh) firstHit = iy;
        if (u <= uMaxThresh) lastSafe = iy;
      }
      m_geoEtaMin[ix] = firstHit >= 0 ? std::max(0.0f, (firstHit - 1) / static_cast<float>(baked::GeoHeight - 1)) : 2.0f;
      m_geoEtaMax[ix] = lastSafe >= 0 ? std::min(1.0f, (lastSafe + 1) / static_cast<float>(baked::GeoHeight - 1)) : 0.0f;
    }
  }
  glBindBuffer(GL_ARRAY_BUFFER, m_starBuffer);
  glBufferData(GL_ARRAY_BUFFER, stars.size(), nullptr, GL_DYNAMIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, m_bodyBuffer);
  glBufferData(GL_ARRAY_BUFFER, MaxBodies * sizeof(Point), nullptr, GL_STREAM_DRAW);
  // The far galaxies: free point lights in the layout of Point.
  glBindBuffer(GL_ARRAY_BUFFER, m_farBuffer);
  glBufferData(GL_ARRAY_BUFFER, far.size(), far.data(), GL_STATIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  for (unsigned read : m_reads)
  {
    glBindBuffer(GL_PIXEL_PACK_BUFFER, read);
    glBufferData(GL_PIXEL_PACK_BUFFER, 4, nullptr, GL_STREAM_READ);
  }
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glGenTextures(1, &m_cube);
  glBindTexture(GL_TEXTURE_CUBE_MAP, m_cube);
  for (int face = 0; face < 6; ++face)
    glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGB8, baked::Face, baked::Face, 0, GL_RGB, GL_UNSIGNED_BYTE,
                 sky.data() + static_cast<size_t>(face) * baked::Face * baked::Face * 3);
  glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
  glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
  glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
  m_noise = Texture2D(GL_R8, baked::NoiseWidth, baked::NoiseHeight, GL_RED, GL_UNSIGNED_BYTE, noise.data(), true, true);
  m_atlas = Texture2D(GL_RG8, baked::AtlasWidth, baked::AtlasHeight, GL_RG, GL_UNSIGNED_BYTE, atlas.data(), true, false);
  m_planetMap = Texture2D(GL_RGB8, baked::PlanetWidth, baked::PlanetHeight, GL_RGB, GL_UNSIGNED_BYTE, planet.data(), true, true);
  m_ringMap = Texture2D(GL_RGBA8, baked::RingCount, 1, GL_RGBA, GL_UNSIGNED_BYTE, rings.data(), true, false);
  m_moonMap = Texture2D(GL_RGB8, baked::MoonWidth, baked::MoonHeight, GL_RGB, GL_UNSIGNED_BYTE, moon.data(), true, true);
  m_map = Texture2D(GL_RGB8, baked::GalaxyMap, baked::GalaxyMap, GL_RGB, GL_UNSIGNED_BYTE, map.data(), true, false);
  // 3D volumes: tiling cloud noise for Betelgeuse, plus sparse 256^3 brick atlases and 32^3 EDT indirection maps.
  const auto volume = [](int internal, int w, int h, int d, unsigned format, const void* data, bool repeat, bool linear)
  {
    unsigned texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_3D, texture);
    glTexImage3D(GL_TEXTURE_3D, 0, internal, w, h, d, 0, format, GL_UNSIGNED_BYTE, data);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    for (GLenum axis : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R}) glTexParameteri(GL_TEXTURE_3D, axis, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    return texture;
  };
  m_clouds = volume(GL_RGB8, baked::CloudSize, baked::CloudSize, baked::CloudSize, GL_RGB, clouds.data(), true, true);
  m_nebulaInd = volume(GL_RGBA8, baked::BrickGrid, baked::BrickGrid, baked::BrickGrid, GL_RGBA, nebInd.data(), false, false);
  m_nebulaBricks = volume(GL_RGBA8, baked::NebulaAtlas[0], baked::NebulaAtlas[1], baked::NebulaAtlas[2], GL_RGBA, nebBricks.data(), false, true);
  m_clusterInd = volume(GL_RGBA8, baked::BrickGrid, baked::BrickGrid, baked::BrickGrid, GL_RGBA, cluInd.data(), false, false);
  m_clusterBricks = volume(GL_R8, baked::ClusterAtlas[0], baked::ClusterAtlas[1], baked::ClusterAtlas[2], GL_RED, cluBricks.data(), false, true);
  glBindTexture(GL_TEXTURE_3D, 0);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  m_bend = Texture2D(GL_R32F, BendCount, 1, GL_RED, GL_FLOAT, nullptr, false, false);
  m_images = Texture2D(GL_RGBA32F, ImageCount, 2, GL_RGBA, GL_FLOAT, nullptr, false, false);
  m_geo = Texture2D(GL_R16F, baked::GeoWidth, baked::GeoHeight, GL_RED, GL_HALF_FLOAT, geo.data(), false, false);
  m_phase = Texture2D(GL_RGBA32F, 2 * PhaseHalf, 1, GL_RGBA, GL_FLOAT, nullptr, false, false);
  m_bounds = Texture2D(GL_RGBA32F, BoundsCount, 2, GL_RGBA, GL_FLOAT, nullptr, false, false);
  glGenTextures(1, &m_clusterLight);
  glBindTexture(GL_TEXTURE_3D, m_clusterLight);
  glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  for (GLenum axis : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R}) glTexParameteri(GL_TEXTURE_3D, axis, GL_CLAMP_TO_EDGE);
  glBindTexture(GL_TEXTURE_3D, 0);
  m_packed.texture = Texture2D(GL_RGBA8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, nullptr, false, false);
  m_packed.width = 1, m_packed.height = 1;
  glGenFramebuffers(1, &m_packed.buffer);
  glBindFramebuffer(GL_FRAMEBUFFER, m_packed.buffer);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_packed.texture, 0);
  if (!Float(m_meter, MeterSize, MeterSize, true, TargetFormat::R16f) && m_error.empty()) m_error = "the GPU cannot draw into a 16-bit float target";
  glBindTexture(GL_TEXTURE_2D, 0);
  glBindFramebuffer(GL_FRAMEBUFFER, m_screen);
  if (!m_error.empty())
  {
    Release();
    return false;
  }
  m_ready = true;
  return true;
}

void Renderer::Release()
{
  const unsigned buffers[] = {m_quadBuffer, m_skyMeshVbo, m_skyMeshIbo, m_diskMeshVbo, m_diskMeshIbo, m_diskBandVbo, m_diskBandIbo, m_starBuffer, m_bodyBuffer, m_textBuffer, m_farBuffer, m_reads[0], m_reads[1]};
  const unsigned textures[] = {m_cube, m_noise, m_atlas, m_bend, m_images, m_geo, m_phase, m_bounds, m_planetMap, m_ringMap, m_moonMap,
                               m_clouds, m_nebulaInd, m_nebulaBricks, m_clusterInd, m_clusterBricks, m_clusterLight, m_map};
  glDeleteBuffers(13, buffers);
  glDeleteTextures(18, textures);
  if (m_sceneStencil) glDeleteRenderbuffers(1, &m_sceneStencil);
  m_sceneStencil = 0;
  m_hasStencil = m_depthStencil = false;
  m_uniforms.clear();
  m_clockKey.clear();
  m_starRaw.clear();
  m_starQuiet.clear();
  m_starApparent.clear();
  m_starCacheValid = false;
  m_priShift.clear();
  m_priGain.clear();
  m_secAngle.clear();
  m_secGain.clear();
  m_lightLampCount = 0;
  m_galReady = m_galPrevValid = false;
  m_galFront = m_galStrip = 0;
  const auto drop = [](Target& target)
  {
    if (target.buffer) glDeleteFramebuffers(1, &target.buffer);
    if (target.texture) glDeleteTextures(1, &target.texture);
    target = Target{};
  };
  drop(m_scene), drop(m_cloud[0]), drop(m_cloud[1]), drop(m_gal[0]), drop(m_gal[1]), drop(m_down8), drop(m_meter), drop(m_packed);
  for (auto& level : m_glow)
    for (Target& target : level) drop(target);
  for (unsigned* program : {&m_sky, &m_skyMesh, &m_skyPlain, &m_field, &m_fieldPlain, &m_points, &m_diskBand, &m_diskMesh, &m_disk, &m_beam, &m_globe, &m_nebula, &m_dust, &m_copy, &m_down4, &m_sun, &m_blur, &m_glowSum, &m_tone, &m_pack, &m_glyph, &m_galaxy, &m_galaxyReproj})
  {
    if (*program) glDeleteProgram(*program);
    *program = 0;
  }
  m_quadBuffer = m_skyMeshVbo = m_skyMeshIbo = m_diskMeshVbo = m_diskMeshIbo = m_diskBandVbo = m_diskBandIbo = m_starBuffer = m_bodyBuffer = m_textBuffer = m_farBuffer = m_reads[0] = m_reads[1] = 0;
  m_skyMeshIndices = m_diskMeshIndices = m_diskBandIndices = 0;
  m_cube = m_noise = m_atlas = m_bend = m_images = m_geo = m_phase = m_bounds = m_planetMap = m_ringMap = m_moonMap = 0;
  m_clouds = m_nebulaInd = m_nebulaBricks = m_clusterInd = m_clusterBricks = m_clusterLight = m_map = 0;
  m_tableRadius = m_tableSpeed = m_phaseRadius = m_phaseSpeed = 0;
  m_exposure = 1, m_mean = 0, m_frames = 0;
  m_ready = false;
}

// Packs the 97 angular sky tiles contiguously into m_starBuffer when camera moves past rebuildRad or style flips.
// Keeps Pleiades ClusterMembers at 0..ClusterMembers-1 (Tile 0), tracks Betelgeuse's new vertex index, and sorts each
// far tile brightest-first for exact interval-max prefix culling (zero Mali IDVS glDrawElements stalls).
void Renderer::UpdateStarTiles(const Vec3& eye, bool deep)
{
  const float rebuildRad = std::max(8.0f, 0.08f * std::sqrt(Dot(eye, eye)));
  const Vec3 delta{eye.x - m_starCacheEye.x, eye.y - m_starCacheEye.y, eye.z - m_starCacheEye.z};
  if (m_starCacheValid && m_starCacheDeep == deep && Dot(delta, delta) <= rebuildRad * rebuildRad) return;
  auto tileOf = [](float dx, float dy, float dz, float d2) -> int
  {
    if (d2 < 400.0f) return 0;  // local < 20 pc bubble
    const float ax = std::fabs(dx), ay = std::fabs(dy), az = std::fabs(dz);
    int face = 0;
    float u = 0, v = 0;
    if (ax >= ay && ax >= az) { face = dx >= 0 ? 0 : 1; u = dy / ax; v = dz / ax; }
    else if (ay >= az)        { face = dy >= 0 ? 2 : 3; u = dx / ay; v = dz / ay; }
    else                      { face = dz >= 0 ? 4 : 5; u = dx / az; v = dy / az; }
    const int iu = std::clamp(static_cast<int>((u + 1.0f) * (0.5f * StarGrid)), 0, StarGrid - 1);
    const int iv = std::clamp(static_cast<int>((v + 1.0f) * (0.5f * StarGrid)), 0, StarGrid - 1);
    return 1 + face * StarGrid * StarGrid + iv * StarGrid + iu;
  };
  int counts[StarTileCount] = {};
  Vec3 dirSum[StarTileCount] = {};
  float minD2[StarTileCount], peakL[StarTileCount];
  for (int t = 0; t < StarTileCount; ++t) minD2[t] = 1e30f, peakL[t] = 0.0f;
  const int nStars = static_cast<int>(m_starRaw.size());
  counts[0] = baked::ClusterMembers;
  for (int i = baked::ClusterMembers; i < nStars; ++i)
  {
    if (!deep && !m_starQuiet[i]) continue;
    const RawStar& s = m_starRaw[i];
    const float dx = s.x - eye.x, dy = s.y - eye.y, dz = s.z - eye.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    const int t = tileOf(dx, dy, dz, d2);
    ++counts[t];
    if (t > 0)
    {
      const float invD = 1.0f / std::sqrt(d2);
      dirSum[t].x += dx * invD, dirSum[t].y += dy * invD, dirSum[t].z += dz * invD;
      if (d2 < minD2[t]) minD2[t] = d2;
      const float l = std::min(s.peak10 * 100.0f / std::max(d2, 0.25f), StarCap);
      if (l > peakL[t]) peakL[t] = l;
    }
  }
  int cursor[StarTileCount] = {}, total = 0;
  float minCos[StarTileCount];
  for (int t = 0; t < StarTileCount; ++t)
  {
    m_starTiles[t].start = cursor[t] = total;
    m_starTiles[t].count = counts[t];
    total += counts[t];
    m_starTiles[t].dir = (t > 0 && counts[t] > 0) ? Unit(dirSum[t]) : Vec3{0, 0, 1};
    m_starTiles[t].minDist = (t > 0 && counts[t] > 0) ? std::sqrt(minD2[t]) : 20.0f;
    m_starTiles[t].peakLight = peakL[t];
    minCos[t] = 1.0f;
  }
  std::vector<RawStar> packed(static_cast<size_t>(total));
  m_starApparent.assign(static_cast<size_t>(total), 0.0f);
  for (int i = 0; i < baked::ClusterMembers; ++i) packed[cursor[0]++] = m_starRaw[i];
  struct TileEntry { RawStar star; float app; int rawIdx; };
  std::vector<TileEntry> tileBuf;
  std::vector<int> tileRaw(static_cast<size_t>(total), -1);
  m_supergiantRow = -1;
  for (int i = baked::ClusterMembers; i < nStars; ++i)
  {
    if (!deep && !m_starQuiet[i]) continue;
    const RawStar& s = m_starRaw[i];
    const float dx = s.x - eye.x, dy = s.y - eye.y, dz = s.z - eye.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    const int t = tileOf(dx, dy, dz, d2);
    const int dst = cursor[t]++;
    packed[dst] = s;
    tileRaw[dst] = i;
    m_starApparent[dst] = std::min(s.peak10 * 100.0f / std::max(d2, 0.25f), StarCap);
    if (i == baked::Supergiant) m_supergiantRow = dst;
    if (t > 0)
    {
      const float invD = 1.0f / std::sqrt(d2);
      const float c = (dx * m_starTiles[t].dir.x + dy * m_starTiles[t].dir.y + dz * m_starTiles[t].dir.z) * invD;
      if (c < minCos[t]) minCos[t] = c;
    }
  }
  // Sort each far angular tile (1..54) brightest-first so Draw() submits only the visible prefix via binary search.
  for (int t = 1; t < StarTileCount; ++t)
  {
    const int start = m_starTiles[t].start, cnt = m_starTiles[t].count;
    m_starTiles[t].halfAngle = cnt > 0 ? std::acos(std::clamp(minCos[t], -1.0f, 1.0f)) : 0.0f;
    if (cnt <= 1) continue;
    tileBuf.resize(static_cast<size_t>(cnt));
    for (int k = 0; k < cnt; ++k) tileBuf[k] = {packed[start + k], m_starApparent[start + k], tileRaw[start + k]};
    std::sort(tileBuf.begin(), tileBuf.end(), [](const TileEntry& a, const TileEntry& b) { return a.app > b.app; });
    for (int k = 0; k < cnt; ++k)
    {
      packed[start + k] = tileBuf[k].star;
      m_starApparent[start + k] = tileBuf[k].app;
      if (tileBuf[k].rawIdx == baked::Supergiant) m_supergiantRow = start + k;
    }
  }
  glBindBuffer(GL_ARRAY_BUFFER, m_starBuffer);
  if (total > 0) glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<size_t>(total) * sizeof(RawStar), packed.data());
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  m_starCacheEye = eye;
  m_starCacheDeep = deep;
  m_starCacheValid = true;
}

// Builds the 32^3 RGBA8 pre-integrated directional irradiance field for the Pleiades lamps once per lamp set.
void Renderer::UpdateClusterLight(const ClusterView& cluster)
{
  bool same = cluster.lamps == m_lightLampCount && m_lightLampCount > 0;
  for (int k = 0; same && k < cluster.lamps; ++k)
    same = cluster.lamp[k].place.x == m_lightLamps[k].place.x && cluster.lamp[k].place.y == m_lightLamps[k].place.y
           && cluster.lamp[k].place.z == m_lightLamps[k].place.z && cluster.lamp[k].power == m_lightLamps[k].power;
  if (same) return;
  const size_t cells = static_cast<size_t>(LightGrid) * LightGrid * LightGrid;
  std::vector<float> raw(cells * 4, 0.0f);
  float maxI0 = 1e-4f;
  const float invN = 2.0f / LightGrid;
  for (int iz = 0; iz < LightGrid; ++iz)
  {
    const float pz = (iz + 0.5f) * invN - 1.0f;
    for (int iy = 0; iy < LightGrid; ++iy)
    {
      const float py = (iy + 0.5f) * invN - 1.0f;
      float* row = raw.data() + (static_cast<size_t>(iz) * LightGrid + iy) * LightGrid * 4;
      for (int ix = 0; ix < LightGrid; ++ix)
      {
        const float px = (ix + 0.5f) * invN - 1.0f;
        float i0 = 0.0f, wx = 0.0f, wy = 0.0f, wz = 0.0f;
        for (int k = 0; k < cluster.lamps; ++k)
        {
          const float ax = px - cluster.lamp[k].place.x, ay = py - cluster.lamp[k].place.y, az = pz - cluster.lamp[k].place.z;
          const float r2 = ax * ax + ay * ay + az * az;
          const float a = cluster.lamp[k].power / (r2 + 0.0012f);
          const float invR = 1.0f / std::sqrt(std::max(r2, 1e-8f));
          i0 += a;
          wx += a * ax * invR;
          wy += a * ay * invR;
          wz += a * az * invR;
        }
        row[ix * 4 + 0] = i0;
        row[ix * 4 + 1] = wx;
        row[ix * 4 + 2] = wy;
        row[ix * 4 + 3] = wz;
        if (i0 > maxI0) maxI0 = i0;
      }
    }
  }
  std::vector<unsigned char> bytes(cells * 4, 0);
  const float invMax = 1.0f / maxI0;
  for (size_t c = 0; c < cells; ++c)
  {
    const float i0 = raw[c * 4 + 0], invI0 = i0 > 1e-6f ? (1.0f / i0) : 0.0f;
    const auto q = [](float v) -> unsigned char { return static_cast<unsigned char>(std::clamp(std::lround(v * 255.0f), 0L, 255L)); };
    bytes[c * 4 + 0] = q(std::sqrt(std::clamp(i0 * invMax, 0.0f, 1.0f)));
    bytes[c * 4 + 1] = q(0.5f + 0.5f * std::clamp(raw[c * 4 + 1] * invI0, -1.0f, 1.0f));
    bytes[c * 4 + 2] = q(0.5f + 0.5f * std::clamp(raw[c * 4 + 2] * invI0, -1.0f, 1.0f));
    bytes[c * 4 + 3] = q(0.5f + 0.5f * std::clamp(raw[c * 4 + 3] * invI0, -1.0f, 1.0f));
  }
  glBindTexture(GL_TEXTURE_3D, m_clusterLight);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage3D(GL_TEXTURE_3D, 0, GL_RGBA8, LightGrid, LightGrid, LightGrid, 0, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glBindTexture(GL_TEXTURE_3D, 0);
  m_lightMax = maxI0;
  m_lightLampCount = cluster.lamps;
  m_lightLamps = cluster.lamp;
}

// The light path tables for the camera of this frame. Skips rebuild when camera state barely moved (< 0.06% radius).
void Renderer::Lens(const HoleView& hole)
{
  const bool moved = m_tableRadius <= 0 || std::fabs(hole.radius - m_tableRadius) > hole.radius * 6e-4
                     || std::fabs(hole.speed - m_tableSpeed) > 2e-4;
  const bool needBend = moved;
  const bool needPhase = hole.disk > 0 && (moved || m_phaseRadius <= 0);
  if (!needBend && !needPhase) return;
  const CameraState camera = moved ? Moving(hole.radius, hole.speed) : m_camera;
  m_camera = camera;
  if (needBend)
  {
    const BendTable bend = Bend(camera, BendCount);
    const std::vector<float> angles(bend.angle.begin(), bend.angle.end()), images = StarImages(bend, ImageCount);
    glBindTexture(GL_TEXTURE_2D, m_bend);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, BendCount, 1, GL_RED, GL_FLOAT, angles.data());
    glBindTexture(GL_TEXTURE_2D, m_images);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, ImageCount, 2, GL_RGBA, GL_FLOAT, images.data());
    m_shadow = static_cast<float>(bend.shadow), m_first = static_cast<float>(bend.first);
    float maxShift = 0.0f, maxSec = 0.0f;
    m_priShift.resize(ImageCount);
    m_priGain.resize(ImageCount);
    m_secAngle.resize(ImageCount);
    m_secGain.resize(ImageCount);
    for (int i = 0; i < ImageCount; ++i)
    {
      const float t = static_cast<float>(i) / (ImageCount - 1), source = Pi * t * t;
      const float shift = std::fabs(images[i * 4] - source);
      maxShift = std::max(maxShift, shift);
      maxSec = std::max(maxSec, images[i * 4 + 2]);
      m_priShift[i] = shift;
      m_priGain[i] = images[i * 4 + 1];
      m_secAngle[i] = images[i * 4 + 2];
      m_secGain[i] = images[i * 4 + 3];
    }
    m_maxPrimaryShift = maxShift;
    m_maxSecondaryAngle = maxSec;
    m_tableRadius = hole.radius, m_tableSpeed = hole.speed;
  }
  if (needPhase)
  {
    const PhaseTable phase = CameraPhases(camera, PhaseHalf);
    glBindTexture(GL_TEXTURE_2D, m_phase);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2 * PhaseHalf, 1, GL_RGBA, GL_FLOAT, phase.data.data());
    m_widest = static_cast<float>(phase.widest), m_phaseFirst = static_cast<float>(phase.first);
    // Conservative per-crossing widest bounds AND per-azimuth look-angle intervals (rejects empty sky & shadow interior).
    m_widestK[0] = m_widest;
    m_widestK[1] = m_shadow + 0.02f;
    m_widestK[2] = m_shadow + 0.02f;
    std::array<float, BoundsCount * 4> rawBounds;
    for (int b = 0; b < BoundsCount; ++b)
      rawBounds[b * 4] = Pi, rawBounds[b * 4 + 1] = -1.0f, rawBounds[b * 4 + 2] = Pi, rawBounds[b * 4 + 3] = -1.0f;
    const double spanR = std::max(phase.widest - phase.shadow, 2.0 * phase.first);
    const double logFirst = std::log(phase.first), logSpan = std::log(spanR) - logFirst;
    const float binWidth = Pi / BoundsCount;
    for (int idx = 0; idx < 2 * PhaseHalf; ++idx)
    {
      const float* row = phase.data.data() + idx * 4;
      const float bCoord = row[2], invPs = row[3];
      if (bCoord < 0.0f || invPs <= 0.0f) continue;
      float look = 0.0f;
      if (idx < PhaseHalf)
      {
        const double t = idx * (1.0 / (PhaseHalf - 1));
        look = static_cast<float>(idx == PhaseHalf - 1 ? std::max(0.0, phase.shadow - 1e-9) : phase.shadow * (1.0 - (1.0 - t) * (1.0 - t)));
      }
      else
      {
        const int j = idx - PhaseHalf;
        look = static_cast<float>(j == PhaseHalf - 1 ? phase.widest : phase.shadow + std::exp(logFirst + j * (1.0 / (PhaseHalf - 1)) * logSpan));
      }
      const float turn = row[0], offset = row[1];
      if (idx >= PhaseHalf)
      {
        if (turn > std::max(0.0f, offset + Pi)) m_widestK[1] = std::max(m_widestK[1], look + 0.02f);
        if (turn > std::max(0.0f, offset + 2.0f * Pi)) m_widestK[2] = std::max(m_widestK[2], look + 0.02f);
      }
      const int bi0 = std::clamp(static_cast<int>(std::floor(bCoord * (baked::GeoWidth - 1))), 0, baked::GeoWidth - 1);
      const int bi1 = std::min(bi0 + 1, baked::GeoWidth - 1);
      const float etaMin = std::min(m_geoEtaMin[bi0], m_geoEtaMin[bi1]);
      if (etaMin > 1.5f) continue;
      const float halfSpan = turn - etaMin / invPs;
      if (halfSpan < 0.0f) continue;
      const float sLo = -offset - halfSpan, sHi = -offset + halfSpan;
      const float etaMax = std::max(m_geoEtaMax[bi0], m_geoEtaMax[bi1]);
      const float innerHalf = etaMax < 0.995f ? (turn - etaMax / invPs) : -1.0f;
      const float inLo = -offset - innerHalf, inHi = -offset + innerHalf;
      for (int k = 0; k < 3; ++k)
      {
        const float kBase = k * Pi;
        const float a = std::max(sLo, kBase), b = std::min(sHi, kBase + Pi);
        if (b < a) continue;
        const int b0 = std::clamp(static_cast<int>(std::floor((a - kBase) / binWidth)), 0, BoundsCount - 1);
        const int b1 = std::clamp(static_cast<int>(std::floor((b - kBase) / binWidth)), 0, BoundsCount - 1);
        const int slotOff = k == 0 ? 0 : 2;
        for (int bin = b0; bin <= b1; ++bin)
        {
          if (innerHalf > 0.0f)
          {
            const float binA = kBase + bin * binWidth, binB = binA + binWidth;
            if (binA > inLo && binB < inHi) continue;
          }
          float& loRef = rawBounds[bin * 4 + slotOff];
          float& hiRef = rawBounds[bin * 4 + slotOff + 1];
          if (look < loRef) loRef = look;
          if (look > hiRef) hiRef = look;
        }
      }
    }
    // Dilate bounds tightly: +/-1 azimuth bin and 0.003 rad pad (band shader adds explicit 5-px edge margins).
    std::array<float, BoundsCount * 4> padded;
    for (int bin = 0; bin < BoundsCount; ++bin)
    {
      for (int s = 0; s < 2; ++s)
      {
        const int reach = s == 0 ? 1 : 2;
        const float pad = s == 0 ? 0.003f : 0.005f;
        float lo = Pi, hi = -1.0f;
        for (int d = -reach; d <= reach; ++d)
        {
          const int nb = std::clamp(bin + d, 0, BoundsCount - 1);
          const float nlo = rawBounds[nb * 4 + s * 2], nhi = rawBounds[nb * 4 + s * 2 + 1];
          if (nhi >= nlo) lo = std::min(lo, nlo), hi = std::max(hi, nhi);
        }
        padded[bin * 4 + s * 2] = hi >= lo ? std::max(0.0f, lo - pad) : Pi;
        padded[bin * 4 + s * 2 + 1] = hi >= lo ? std::min(Pi, hi + pad) : -1.0f;
      }
    }
    glBindTexture(GL_TEXTURE_2D, m_bounds);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, BoundsCount, 1, GL_RGBA, GL_FLOAT, padded.data());
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 1, BoundsCount, 1, GL_RGBA, GL_FLOAT, rawBounds.data());
    m_widestK[1] = std::min(m_widestK[1], m_widest);
    m_widestK[2] = std::min(m_widestK[2], m_widest);
    m_phaseRadius = hole.radius, m_phaseSpeed = hole.speed;
  }
}

// One quad over the whole viewport.
void Renderer::Quad()
{
  glBindBuffer(GL_ARRAY_BUFFER, m_quadBuffer);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

bool Renderer::Draw(const Frame& frame, const Settings& settings, const ClockText& clock, float seconds, int x, int y, int width, int height)
{
  if (!m_ready || width <= 0 || height <= 0) return false;
  // The tables come first: the light path code throws for a camera that cannot exist, and no GL state has changed yet.
  const HoleView& hole = frame.hole;
  const bool lens = hole.radius > 0;
  if (lens) Lens(hole);
  // A 4K GUI shades a quarter of the screen pixels in the scene target; the last pass scales the scene to the screen.
  const int sceneHeight = std::min(height, SceneLines), sceneWidth = std::max(width * sceneHeight / height, 1);
  if (sceneWidth != m_scene.width || sceneHeight != m_scene.height)
  {
    bool complete = Float(m_scene, sceneWidth, sceneHeight, false, TargetFormat::R11f);
    // Attach an on-chip stencil buffer to m_scene for hardware early-stencil split disk rendering.
    if (m_sceneStencil) glDeleteRenderbuffers(1, &m_sceneStencil);
    m_sceneStencil = 0;
    m_hasStencil = m_depthStencil = false;
    if (complete)
    {
      glBindFramebuffer(GL_FRAMEBUFFER, m_scene.buffer);
      glGenRenderbuffers(1, &m_sceneStencil);
      glBindRenderbuffer(GL_RENDERBUFFER, m_sceneStencil);
      glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, sceneWidth, sceneHeight);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_sceneStencil);
      if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
        m_hasStencil = true;
      else
      {
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, sceneWidth, sceneHeight);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, m_sceneStencil);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
          m_hasStencil = m_depthStencil = true;
        else
        {
          glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
          glDeleteRenderbuffers(1, &m_sceneStencil);
          m_sceneStencil = 0;
        }
      }
      glBindRenderbuffer(GL_RENDERBUFFER, 0);
    }
    for (Target& target : m_cloud)
      complete = Float(target, std::max(sceneWidth / CloudDiv, 1), std::max(sceneHeight / CloudDiv, 1), false, TargetFormat::Rgba16f) && complete;
    for (Target& target : m_gal)
    {
      if (target.buffer) glDeleteFramebuffers(1, &target.buffer);
      if (target.texture) glDeleteTextures(1, &target.texture);
      target = Target{};
    }
    m_galReady = m_galPrevValid = false;
    m_galFront = m_galStrip = 0;
    complete = Float(m_down8, std::max(sceneWidth / 8, 1), std::max(sceneHeight / 8, 1), false, TargetFormat::R11f) && complete;
    for (int level = 0; level < 4; ++level)
      for (int slotIdx = 0; slotIdx < 2; ++slotIdx)
      {
        const TargetFormat fmt = level < 2 ? TargetFormat::R11f : TargetFormat::Rgba16f;
        complete = Float(m_glow[level][slotIdx], std::max(sceneWidth / Glow[level].scale, 1), std::max(sceneHeight / Glow[level].scale, 1), false, fmt) && complete;
      }
    if (!complete)
    {
      Release();
      m_error = "the GPU cannot draw into a 16-bit float target";
      glBindFramebuffer(GL_FRAMEBUFFER, m_screen);
      return false;
    }
  }

  // Exposure. The light meter of a frame is read two frames later, so the read never waits for the GPU.
  const unsigned slot = m_frames % 2;
  bool metered = false;
  if (m_frames >= 2)
  {
    glBindBuffer(GL_PIXEL_PACK_BUFFER, m_reads[slot]);
    if (const void* bytes = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, 4, GL_MAP_READ_BIT))
    {
      const unsigned char* value = static_cast<const unsigned char*>(bytes);
      m_mean = (value[0] + value[1] / 255.0f) / 255.0f;
      metered = true;
      glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
    }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  }
  m_exposure = NextExposure(m_exposure, metered ? m_mean : frame.target, frame.target, frame.limit, seconds);

  glDisable(GL_DEPTH_TEST);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_BLEND);
  const float tanX = (ScreenWidth / 2) / baked::Focal, tanY = tanX * height / width;
  const float camera[9] = {frame.right.x, frame.right.y, frame.right.z, frame.up.x, frame.up.y, frame.up.z,
                           frame.forward.x, frame.forward.y, frame.forward.z};
  // Column-major: clip = (right / tanX, up / tanY, forward) . direction
  const float view[9] = {frame.right.x / tanX, frame.up.x / tanY, frame.forward.x, frame.right.y / tanX, frame.up.y / tanY,
                         frame.forward.y, frame.right.z / tanX, frame.up.z / tanY, frame.forward.z};
  const float pixel = sceneHeight / ScreenHeight;
  const Vec3 toHole = lens ? hole.direction : Vec3{0, 0, 1};
  const auto vec3 = [this](unsigned program, const char* name, const Vec3& v) { glUniform3f(At(program, name), v.x, v.y, v.z); };
  // A pass over the whole target: each pixel takes a view ray.
  const auto looking = [&](unsigned program)
  {
    glUseProgram(program);
    glUniformMatrix3fv(At(program, "uCamera"), 1, GL_FALSE, camera);
    glUniform2f(At(program, "uTan"), tanX, tanY);
    glUniform4f(At(program, "uFrame"), static_cast<float>(m_camera.radius), static_cast<float>(m_camera.beta),
                static_cast<float>(m_camera.w), static_cast<float>(m_camera.gamma));
    vec3(program, "uHole", toHole);
  };
  // A pass of point lights, for the primary and the secondary image that the hole makes of each light.
  const auto lights = [&](unsigned program, float gain, int count)
  {
    glUniformMatrix3fv(At(program, "uView"), 1, GL_FALSE, view);
    vec3(program, "uHole", toHole);
    glUniform1f(At(program, "uPixel"), pixel);
    glUniform1f(At(program, "uSeen"), 1.5e-4f);
    for (int second = 0; second <= (lens ? 1 : 0); ++second)
    {
      glUniform4f(At(program, "uPass"), static_cast<float>(second), gain, m_shadow, lens ? 1.0f : 0.0f);
      glDrawArrays(GL_POINTS, 0, count);
    }
  };
  // The point lights of one buffer in the layout of Point.
  const auto points = [&](unsigned buffer, int count, float gain)
  {
    glBlendFunc(GL_ONE, GL_ONE);
    glUseProgram(m_points);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Point), reinterpret_cast<void*>(offsetof(Point, light)));
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(Point), reinterpret_cast<void*>(offsetof(Point, soft)));
    lights(m_points, gain, count);
    glDisableVertexAttribArray(1);
    glDisableVertexAttribArray(2);
  };
  const bool disk = lens && hole.disk > 0, jet = disk && hole.jet > 0.004f;
  // Computes the screen bounding box of a ball of radius `reach` at `centre` in a target of size (boxW, boxH).
  const auto projectBox = [&](const Vec3& centre, float reach, int boxW, int boxH, int& left, int& bottom, int& right, int& top)
  {
    const float focal = boxW / (2 * tanX);                            // target pixels per unit of tangent
    const float distance = std::sqrt(Dot(centre, centre));
    const float x = Dot(centre, frame.right), y = Dot(centre, frame.up), z = Dot(centre, frame.forward);
    left = 0, bottom = 0, right = boxW, top = boxH;
    if (z > 1.5f * reach)
    {
      const float sine = reach / distance, tangent = sine / std::sqrt(1 - sine * sine), offAxis = (x * x + y * y) / (z * z);
      if (tangent * tangent * offAxis < 0.25f)
      {
        const float half = 1.15f * tangent * (1 + offAxis) * focal + 2, centreX = x / z * focal + boxW * 0.5f, centreY = y / z * focal + boxH * 0.5f;
        left = std::clamp(static_cast<int>(std::floor(centreX - half)), 0, boxW), right = std::clamp(static_cast<int>(std::ceil(centreX + half)), 0, boxW);
        bottom = std::clamp(static_cast<int>(std::floor(centreY - half)), 0, boxH), top = std::clamp(static_cast<int>(std::ceil(centreY + half)), 0, boxH);
      }
    }
    else if (z < -reach)
      return false;                                                   // behind the camera
    return right > left && top > bottom;
  };
  // Sets the scissor box round a ball of radius `reach` at `centre` in the scene target.
  const auto boxed = [&](const Vec3& centre, float reach)
  {
    int left, bottom, right, top;
    if (!projectBox(centre, reach, sceneWidth, sceneHeight, left, bottom, right, top)) return false;
    glScissor(left, bottom, right - left, top - bottom);
    return true;
  };
  // Draws one jet half tightly scissored to the projected bounding spheres along the active axis segment.
  const auto beam = [&](float half)
  {
    const Vec3 holePlace = hole.direction * static_cast<float>(hole.radius);
    const float axisToHole = Dot(hole.normal, holePlace);
    const float maxAlong = std::min(hole.jetFront + 2.0f, 320.0f);
    if (maxAlong <= 6.5f) return;
    int bl = sceneWidth, bb = sceneHeight, br = 0, bt = 0;
    const int sideStart = (half == 0.0f || std::fabs(axisToHole) < 1e-3f) ? -1 : (axisToHole > 0.0f ? (half > 0.0f ? -1 : 1) : (half > 0.0f ? 1 : -1));
    const int sideEnd = (half == 0.0f || std::fabs(axisToHole) < 1e-3f) ? 1 : sideStart;
    constexpr int Segs = 16;
    const float segStep = (maxAlong - 6.0f) / Segs;
    for (int side = sideStart; side <= sideEnd; side += 2)
    {
      for (int i = 0; i <= Segs; ++i)
      {
        const float along = 6.0f + i * segStep;
        const float reach = 4.2f * (0.32f + 0.03f * along);
        const Vec3 pos = holePlace + hole.normal * (static_cast<float>(side) * along);
        int l, b, r, t;
        if (projectBox(pos, reach, sceneWidth, sceneHeight, l, b, r, t))
          bl = std::min(bl, l), bb = std::min(bb, b), br = std::max(br, r), bt = std::max(bt, t);
      }
    }
    if (br <= bl || bt <= bb) return;
    glEnable(GL_SCISSOR_TEST);
    glScissor(bl, bb, br - bl, bt - bb);
    looking(m_beam);
    vec3(m_beam, "uHolePlace", holePlace);
    vec3(m_beam, "uAxis", hole.normal);
    glUniform3fv(At(m_beam, "uTint"), 1, settings.accent2.data());
    glUniform4f(At(m_beam, "uBurst"), hole.jet, hole.jetFront, half, frame.fade);
    Quad();
    glDisable(GL_SCISSOR_TEST);
  };
  glEnableVertexAttribArray(0);

  // Black seam fast path: skip all scene, glow, and meter passes when fade is zero.
  if (frame.fade <= 0)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, m_screen);
    glViewport(x, y, width, height);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    DrawClock(frame, settings, clock, true);
    glDisableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
    m_mean = 0;
    ++m_frames;
    return true;
  }

  // Pre-pass side targets BEFORE binding m_scene so tile-based GPUs (Mali-G52) never flush and reload m_scene mid-frame.
  const GalaxyView& galaxy = frame.galaxy;
  if (galaxy.gain > 0)
  {
    constexpr float GalOverscan = 1.12f;
    const int galW = std::max(sceneWidth / 2, 1), galH = std::max(sceneHeight / 2, 1);
    if (m_gal[0].width != galW || m_gal[0].height != galH)
    {
      Float(m_gal[0], galW, galH, false, TargetFormat::Rgba16f);
      Float(m_gal[1], galW, galH, false, TargetFormat::Rgba16f);
      m_galReady = m_galPrevValid = false;
      m_galFront = m_galStrip = 0;
    }
    const auto renderGalStrip = [&](int slotIdx, const GalPose& pose, int y0, int y1)
    {
      const Target& dst = m_gal[slotIdx];
      glBindFramebuffer(GL_FRAMEBUFFER, dst.buffer);
      glViewport(0, 0, dst.width, dst.height);
      glEnable(GL_SCISSOR_TEST);
      glScissor(0, y0, dst.width, y1 - y0);
      glDisable(GL_BLEND);
      glUseProgram(m_galaxy);
      const float cam[9] = {pose.right.x, pose.right.y, pose.right.z, pose.up.x, pose.up.y, pose.up.z,
                            pose.forward.x, pose.forward.y, pose.forward.z};
      const float axes[9] = {pose.gx.x, pose.gy.x, pose.gz.x, pose.gx.y, pose.gy.y, pose.gz.y, pose.gx.z, pose.gy.z, pose.gz.z};
      glUniformMatrix3fv(At(m_galaxy, "uCamera"), 1, GL_FALSE, cam);
      glUniform2f(At(m_galaxy, "uTan"), pose.tanX, pose.tanY);
      glUniformMatrix3fv(At(m_galaxy, "uGalactic"), 1, GL_FALSE, axes);
      vec3(m_galaxy, "uEye", pose.eye);
      glUniform4f(At(m_galaxy, "uMapPlace"), baked::GalaxySun[0], baked::GalaxySun[1], 1 / baked::GalaxyWidth, baked::GalaxyMap / baked::GalaxyWidth);
      glUniform4f(At(m_galaxy, "uLook"), GalaxyGain, GalaxyDust, GalaxyHeight, GalaxySteps);
      glUniform2f(At(m_galaxy, "uDetail"), GalaxyLevels, 2 * pose.tanY / dst.height);
      Bind(At(m_galaxy, "uMap"), 0, GL_TEXTURE_2D, m_map);
      Quad();
      glBindTexture(GL_TEXTURE_2D, 0);
      glDisable(GL_SCISSOR_TEST);
    };
    const GalPose curPose{galaxy.eye, frame.right, frame.up, frame.forward, galaxy.x, galaxy.y, galaxy.z, tanX * GalOverscan, tanY * GalOverscan};
    const float jumpDist2 = std::max(16.0f, 0.25f * Dot(galaxy.eye, galaxy.eye));
    const bool jumped = m_galReady && (Dot(galaxy.eye - m_galPose[m_galFront].eye, galaxy.eye - m_galPose[m_galFront].eye) > jumpDist2
                                       || Dot(frame.forward, m_galPose[m_galFront].forward) < 0.85f);
    if ((!m_galReady && m_galStrip == 0 && galaxy.gain > 0.03f) || jumped)
    {
      // Synchronous fill only on a direct jump into the galaxy stop (e.g. frame 0 of a test or seek).
      m_galPose[m_galFront] = curPose;
      renderGalStrip(m_galFront, curPose, 0, galH);
      m_galReady = true;
      m_galStrip = 0;
    }
    else if (m_gal[0].buffer && m_gal[1].buffer)
    {
      const int back = m_galReady ? (1 - m_galFront) : m_galFront;
      if (m_galStrip == 0)
      {
        m_galStrips = std::fabs(galaxy.eye.z) < 1.5f ? 28 : 20;
        GalPose target = curPose;
        if (m_galPrevValid && seconds > 0.001f)
        {
          // Extrapolate to the midpoint of the upcoming display window [T, 2T] to cut worst-case cache age 3x.
          const float lead = std::min(1.5f * static_cast<float>(m_galStrips), 0.75f / std::max(seconds, 0.01f));
          const Vec3 dEye{galaxy.eye.x - m_galPrevEye.x, galaxy.eye.y - m_galPrevEye.y, galaxy.eye.z - m_galPrevEye.z};
          const Vec3 dFwd{frame.forward.x - m_galPrevFwd.x, frame.forward.y - m_galPrevFwd.y, frame.forward.z - m_galPrevFwd.z};
          const Vec3 dUp{frame.up.x - m_galPrevUp.x, frame.up.y - m_galPrevUp.y, frame.up.z - m_galPrevUp.z};
          target.eye = {galaxy.eye.x + dEye.x * lead, galaxy.eye.y + dEye.y * lead, galaxy.eye.z + dEye.z * lead};
          target.forward = Unit(Vec3{frame.forward.x + dFwd.x * lead, frame.forward.y + dFwd.y * lead, frame.forward.z + dFwd.z * lead});
          const Vec3 predUp{frame.up.x + dUp.x * lead, frame.up.y + dUp.y * lead, frame.up.z + dUp.z * lead};
          target.right = Unit(Cross(target.forward, predUp));
          target.up = Cross(target.right, target.forward);
        }
        m_galPose[back] = target;
      }
      const int y0 = m_galStrip * galH / m_galStrips;
      const int y1 = (m_galStrip + 1) * galH / m_galStrips;
      renderGalStrip(back, m_galPose[back], y0, y1);
      if (++m_galStrip >= m_galStrips)
      {
        m_galFront = back;
        m_galReady = true;
        m_galStrip = 0;
      }
    }
    m_galPrevEye = galaxy.eye;
    m_galPrevFwd = frame.forward;
    m_galPrevUp = frame.up;
    m_galPrevValid = true;
  }
  else if (m_gal[0].buffer)
  {
    for (Target& target : m_gal)
    {
      if (target.buffer) glDeleteFramebuffers(1, &target.buffer);
      if (target.texture) glDeleteTextures(1, &target.texture);
      target = Target{};
    }
    m_galReady = m_galPrevValid = false;
    m_galFront = m_galStrip = 0;
  }

  const NebulaView& nebula = frame.nebula;
  const ClusterView& cluster = frame.cluster;
  bool hasCloud = false;
  int cloudSL = 0, cloudSB = 0, cloudSR = 0, cloudST = 0;
  if (nebula.share > 0 || cluster.share > 0)
  {
    const Vec3 cloudCentre = nebula.share > 0
      ? (nebula.x * nebula.eye.x + nebula.y * nebula.eye.y + nebula.z * nebula.eye.z) * -1.0f
      : cluster.eye * -1.0f;
    const float cloudReach = nebula.share > 0 ? baked::NebulaHalf : baked::ClusterHalf;
    const int cw = m_cloud[0].width, ch = m_cloud[0].height;
    int left, bottom, right, top;
    if (projectBox(cloudCentre, cloudReach, cw, ch, left, bottom, right, top))
    {
      constexpr int ClearPad = 6, BlurPad = 3;
      const int cl = std::max(0, left - ClearPad), cb = std::max(0, bottom - ClearPad);
      const int cr = std::min(cw, right + ClearPad), ct = std::min(ch, top + ClearPad);
      const int bl = std::max(0, left - BlurPad), bb = std::max(0, bottom - BlurPad);
      const int br = std::min(cw, right + BlurPad), bt = std::min(ch, top + BlurPad);
      glBindFramebuffer(GL_FRAMEBUFFER, m_cloud[0].buffer);
      glViewport(0, 0, cw, ch);
      glEnable(GL_SCISSOR_TEST);
      glScissor(cl, cb, cr - cl, ct - cb);
      glDisable(GL_BLEND);
      glClearColor(0, 0, 0, 0);
      glClear(GL_COLOR_BUFFER_BIT);
      glScissor(left, bottom, right - left, top - bottom);
      if (nebula.share > 0)
      {
        looking(m_nebula);
        vec3(m_nebula, "uEye", nebula.eye);
        const float turn[9] = {nebula.x.x, nebula.y.x, nebula.z.x, nebula.x.y, nebula.y.y, nebula.z.y, nebula.x.z, nebula.y.z, nebula.z.z};
        glUniformMatrix3fv(At(m_nebula, "uTurn"), 1, GL_FALSE, turn);
        glUniform4f(At(m_nebula, "uLook"), NebulaGain * frame.fade * nebula.share, NebulaDust, baked::NebulaExtMax, NebulaSteps);
        glUniform4f(At(m_nebula, "uAtlas"), baked::NebulaHalf, 1.0f / baked::NebulaAtlas[0], 1.0f / baked::NebulaAtlas[1], 1.0f / baked::NebulaAtlas[2]);
        glUniform2f(At(m_nebula, "uScale"), 255.0f / baked::NebulaScaleStep, baked::NebulaScaleBias / baked::NebulaScaleStep);
        Bind(At(m_nebula, "uInd"), 0, GL_TEXTURE_3D, m_nebulaInd);
        Bind(At(m_nebula, "uBricks"), 1, GL_TEXTURE_3D, m_nebulaBricks);
      }
      else
      {
        UpdateClusterLight(cluster);
        looking(m_dust);
        vec3(m_dust, "uEye", cluster.eye);
        glUniform4f(At(m_dust, "uLook"), DustGain * frame.fade * cluster.share, m_lightMax, 0.0f, DustSteps);
        glUniform3fv(At(m_dust, "uShine"), 1, DustShine);
        glUniform4f(At(m_dust, "uAtlas"), baked::ClusterHalf, 1.0f / baked::ClusterAtlas[0], 1.0f / baked::ClusterAtlas[1], 1.0f / baked::ClusterAtlas[2]);
        Bind(At(m_dust, "uInd"), 0, GL_TEXTURE_3D, m_clusterInd);
        Bind(At(m_dust, "uBricks"), 1, GL_TEXTURE_3D, m_clusterBricks);
        Bind(At(m_dust, "uLight"), 2, GL_TEXTURE_3D, m_clusterLight);
      }
      Quad();
      glActiveTexture(GL_TEXTURE2);
      glBindTexture(GL_TEXTURE_3D, 0);
      glActiveTexture(GL_TEXTURE1);
      glBindTexture(GL_TEXTURE_3D, 0);
      glActiveTexture(GL_TEXTURE0);
      glBindTexture(GL_TEXTURE_3D, 0);
      const GLenum cloudAttach = GL_COLOR_ATTACHMENT0;
      glUseProgram(m_blur);
      glBindFramebuffer(GL_FRAMEBUFFER, m_cloud[1].buffer);
      glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &cloudAttach);
      glScissor(bl, cb, br - bl, ct - cb);
      Bind(At(m_blur, "uSource"), 0, GL_TEXTURE_2D, m_cloud[0].texture);
      Blur(1.0f / cw, 0, CloudBlur, 0);
      glBindFramebuffer(GL_FRAMEBUFFER, m_cloud[0].buffer);
      glScissor(bl, bb, br - bl, bt - bb);
      glBindTexture(GL_TEXTURE_2D, m_cloud[1].texture);
      Blur(0, 1.0f / ch, CloudBlur, 0);
      glDisable(GL_SCISSOR_TEST);
      cloudSL = std::max(0, bl * CloudDiv - CloudDiv), cloudSB = std::max(0, bb * CloudDiv - CloudDiv);
      cloudSR = std::min(sceneWidth, br * CloudDiv + CloudDiv), cloudST = std::min(sceneHeight, bt * CloudDiv + CloudDiv);
      hasCloud = true;
    }
  }

  const StarView& star = frame.star;
  const float stillSpin[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  const float starDist = star.disc > 0 ? std::sqrt(Dot(star.centre, star.centre)) : 1.0f;
  const auto setupSun = [&](int mode)
  {
    looking(m_sun);
    vec3(m_sun, "uCentre", star.centre);
    glUniformMatrix3fv(At(m_sun, "uSpin"), 1, GL_FALSE, stillSpin);
    glUniform4f(At(m_sun, "uSurface"), GiantScale, GiantContrast, GiantLane, star.drift);
    glUniform2fv(At(m_sun, "uLimb"), 1, GiantLimb);
    glUniform3fv(At(m_sun, "uHot"), 1, GiantHot);
    glUniform3fv(At(m_sun, "uCool"), 1, GiantCool);
    glUniform4fv(At(m_sun, "uOuter"), 1, GiantOuter);
    glUniform3fv(At(m_sun, "uOuterTint"), 1, GiantTint);
    glUniform4f(At(m_sun, "uMarks"), 0, 0, GiantGain * frame.fade, starDist * 2 * tanX / sceneWidth);
    glUniform1f(At(m_sun, "uShare"), star.disc);
    glUniform1i(At(m_sun, "uMode"), mode);
    Bind(At(m_sun, "uVolume"), 0, GL_TEXTURE_3D, m_clouds);
  };
  bool hasCorona = false;
  int corSL = 0, corSB = 0, corSR = 0, corST = 0;
  if (star.disc >= 0.99f)
  {
    const Target& corona = m_glow[0][0];
    const int cw = corona.width, ch = corona.height;
    int left, bottom, right, top;
    if (projectBox(star.centre, GiantReach, cw, ch, left, bottom, right, top))
    {
      const int cl = std::max(0, left - 2), cb = std::max(0, bottom - 2);
      const int cr = std::min(cw, right + 2), ct = std::min(ch, top + 2);
      glBindFramebuffer(GL_FRAMEBUFFER, corona.buffer);
      glViewport(0, 0, cw, ch);
      glEnable(GL_SCISSOR_TEST);
      glScissor(cl, cb, cr - cl, ct - cb);
      glDisable(GL_BLEND);
      glClearColor(0, 0, 0, 0);
      glClear(GL_COLOR_BUFFER_BIT);
      glScissor(left, bottom, right - left, top - bottom);
      setupSun(1);
      Quad();
      glBindTexture(GL_TEXTURE_3D, 0);
      glDisable(GL_SCISSOR_TEST);
      corSL = std::max(0, left * 4 - 4), corSB = std::max(0, bottom * 4 - 4);
      corSR = std::min(sceneWidth, right * 4 + 4), corST = std::min(sceneHeight, top * 4 + 4);
      hasCorona = true;
    }
  }

  // Bind m_scene once for all scene layers (Passes 1 through 9 stay resident in tile memory).
  glBindFramebuffer(GL_FRAMEBUFFER, m_scene.buffer);
  glViewport(0, 0, sceneWidth, sceneHeight);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_BLEND);
  glDisable(GL_STENCIL_TEST);
  glClearColor(0, 0, 0, 1);
  if (disk && m_hasStencil)
  {
    glClearStencil(0);
    glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  }
  else
    glClear(GL_COLOR_BUFFER_BIT);

  // 1. The far sky, bent round the hole (polar vertex mesh when hole is in view, plain cubemap when unlensed).
  if (frame.sky > 0)
  {
    if (lens)
    {
      const float holeDot = std::clamp(Dot(toHole, frame.forward), -1.0f, 1.0f);
      const float fovDiag = std::atan(std::sqrt(tanX * tanX + tanY * tanY));
      if (holeDot > 0.72f && m_skyMeshIndices > 0)
      {
        const float maxLook = std::min(Pi - 0.04f, std::acos(holeDot) + fovDiag + 0.12f);
        if (m_shadow < maxLook)
        {
          const Vec3 ref = std::fabs(toHole.z) < 0.9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0};
          const Vec3 hx = Unit(Cross(ref, toHole)), hy = Cross(toHole, hx);
          const float logFirst = std::log(m_first);
          const float logMeshSpan = std::log(std::max(maxLook - m_shadow, 2.0f * m_first)) - logFirst;
          glUseProgram(m_skyMesh);
          glUniformMatrix3fv(At(m_skyMesh, "uView"), 1, GL_FALSE, view);
          vec3(m_skyMesh, "uHole", toHole);
          vec3(m_skyMesh, "uHoleX", hx);
          vec3(m_skyMesh, "uHoleY", hy);
          glUniform4f(At(m_skyMesh, "uFrame"), static_cast<float>(m_camera.radius), static_cast<float>(m_camera.beta),
                      static_cast<float>(m_camera.w), static_cast<float>(m_camera.gamma));
          glUniform4f(At(m_skyMesh, "uLens"), m_shadow, logFirst, 1.0f / (std::log(Pi - m_shadow) - logFirst), logMeshSpan);
          glUniform2f(At(m_skyMesh, "uGain"), baked::SkyMax * frame.sky, frame.fade);
          Bind(At(m_skyMesh, "uSky"), 0, GL_TEXTURE_CUBE_MAP, m_cube);
          Bind(At(m_skyMesh, "uBend"), 1, GL_TEXTURE_2D, m_bend);
          glBindBuffer(GL_ARRAY_BUFFER, m_skyMeshVbo);
          glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
          glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_skyMeshIbo);
          glDrawElements(GL_TRIANGLES, m_skyMeshIndices, GL_UNSIGNED_SHORT, nullptr);
          glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        }
      }
      else
      {
        looking(m_sky);
        glUniform4f(At(m_sky, "uLens"), m_shadow, std::log(m_first), 1 / (std::log(Pi - m_shadow) - std::log(m_first)), 1);
        glUniform2f(At(m_sky, "uGain"), baked::SkyMax * frame.sky, frame.fade);
        Bind(At(m_sky, "uSky"), 0, GL_TEXTURE_CUBE_MAP, m_cube);
        Bind(At(m_sky, "uBend"), 1, GL_TEXTURE_2D, m_bend);
        Quad();
      }
    }
    else
    {
      glUseProgram(m_skyPlain);
      glUniformMatrix3fv(At(m_skyPlain, "uCamera"), 1, GL_FALSE, camera);
      glUniform2f(At(m_skyPlain, "uTan"), tanX, tanY);
      glUniform2f(At(m_skyPlain, "uGain"), baked::SkyMax * frame.sky, frame.fade);
      Bind(At(m_skyPlain, "uSky"), 0, GL_TEXTURE_CUBE_MAP, m_cube);
      Quad();
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
  }

  // Outside the star layer of the galaxy: the far galaxies, then reprojected 1080p galaxy cache over the sky.
  glEnable(GL_BLEND);
  if (galaxy.far > 0) points(m_farBuffer, baked::FarGalaxies, frame.fade * galaxy.far);
  if (galaxy.gain > 0 && m_galReady && m_gal[m_galFront].texture)
  {
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(m_galaxyReproj);
    glUniformMatrix3fv(At(m_galaxyReproj, "uCamera"), 1, GL_FALSE, camera);
    glUniform2f(At(m_galaxyReproj, "uTan"), tanX, tanY);
    const float axes[9] = {galaxy.x.x, galaxy.y.x, galaxy.z.x, galaxy.x.y, galaxy.y.y, galaxy.z.y, galaxy.x.z, galaxy.y.z, galaxy.z.z};
    glUniformMatrix3fv(At(m_galaxyReproj, "uGalactic"), 1, GL_FALSE, axes);
    vec3(m_galaxyReproj, "uEye", galaxy.eye);
    const GalPose& gp = m_galPose[m_galFront];
    vec3(m_galaxyReproj, "uCacheEye", gp.eye);
    const auto toGal = [&](const Vec3& v) { return Vec3{Dot(gp.gx, v), Dot(gp.gy, v), Dot(gp.gz, v)}; };
    const Vec3 gr = toGal(gp.right), gu = toGal(gp.up), gf = toGal(gp.forward);
    const float cView[9] = {gr.x / gp.tanX, gu.x / gp.tanY, gf.x, gr.y / gp.tanX, gu.y / gp.tanY, gf.y, gr.z / gp.tanX, gu.z / gp.tanY, gf.z};
    glUniformMatrix3fv(At(m_galaxyReproj, "uCacheView"), 1, GL_FALSE, cView);
    glUniform1f(At(m_galaxyReproj, "uGain"), frame.fade * galaxy.gain);
    Bind(At(m_galaxyReproj, "uGalTex"), 0, GL_TEXTURE_2D, m_gal[m_galFront].texture);
    Quad();
    glBindTexture(GL_TEXTURE_2D, 0);
  }

  // 2. The stars, each at a place in space, as additive points. Contiguous 55-tile angular sky packing in m_starBuffer
  // draws only ~6-12 glDrawArrays calls (~18k vertices vs 160k) with exact per-tile deflection & secondary-gain culling.
  if (frame.stars > 0 && frame.fade > 0)
  {
    UpdateStarTiles(frame.eye, settings.deep);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    const unsigned starProg = lens ? m_field : m_fieldPlain;
    glUseProgram(starProg);
    vec3(starProg, "uEye", frame.eye);
    glUniform3f(At(starProg, "uCap"), StarCap, ClusterCap, static_cast<float>(baked::ClusterMembers));
    glUniform2f(At(starProg, "uHide"), static_cast<float>(m_supergiantRow), frame.star.disc);
    if (lens) Bind(At(m_field, "uImages"), 0, GL_TEXTURE_2D, m_images);
    glEnableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, m_starBuffer);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, baked::StarStride, nullptr);
    glVertexAttribPointer(1, 3, GL_UNSIGNED_SHORT, GL_TRUE, baked::StarStride, reinterpret_cast<void*>(4 * sizeof(float)));
    glUniformMatrix3fv(At(starProg, "uView"), 1, GL_FALSE, view);
    if (lens) vec3(m_field, "uHole", toHole);
    glUniform1f(At(starProg, "uPixel"), pixel);
    // Scale visibility cutoff inversely with dark exposures (< 0.5) with 2x margin below OLED black cutoff.
    const float effSeen = 1.5e-4f / std::clamp(m_exposure * 2.0f, 0.01f, 1.0f);
    glUniform1f(At(starProg, "uSeen"), effSeen);
    const float starGain = frame.fade * frame.stars;
    const Vec3 driftVec{frame.eye.x - m_starCacheEye.x, frame.eye.y - m_starCacheEye.y, frame.eye.z - m_starCacheEye.z};
    const float drift = std::sqrt(Dot(driftVec, driftVec));
    const float fovX = std::atan(tanX), fovY = std::atan(tanY), fovDiag = std::atan(std::sqrt(tanX * tanX + tanY * tanY));
    const auto drawTilePrefix = [&](int t, float gainBound)
    {
      const StarTile& tile = m_starTiles[t];
      if (tile.count <= 0) return;
      if (t == 0)
      {
        glDrawArrays(GL_POINTS, tile.start, tile.count);
        return;
      }
      const float driftScale = tile.minDist / std::max(tile.minDist - drift, 0.5f);
      const float denom = driftScale * driftScale * starGain * gainBound;
      if (denom <= 1e-12f) return;
      const float minApp = effSeen / denom;
      if (tile.peakLight <= minApp) return;
      const auto begin = m_starApparent.begin() + tile.start;
      const auto end = begin + tile.count;
      const int vis = static_cast<int>(std::upper_bound(begin, end, minApp, std::greater<float>()) - begin);
      if (vis > 0) glDrawArrays(GL_POINTS, tile.start, vis);
    };
    if (!lens)
    {
      const float cosX = 1 / std::sqrt(1 + tanX * tanX), sinX = tanX * cosX;
      const float cosY = 1 / std::sqrt(1 + tanY * tanY), sinY = tanY * cosY;
      glUniform4f(At(m_fieldPlain, "uPass"), 0.0f, starGain, 0.0f, 0.0f);
      drawTilePrefix(0, 1.0f);
      for (int t = 1; t < StarTileCount; ++t)
      {
        const StarTile& tile = m_starTiles[t];
        if (tile.count <= 0) continue;
        const float effHalf = tile.halfAngle + std::asin(std::min(drift / tile.minDist, 1.0f)) + 0.025f;
        if (effHalf < 1.5f)
        {
          const float z = Dot(tile.dir, frame.forward);
          if (z < std::cos(std::min(fovDiag + effHalf, Pi))) continue;
          const float sH = std::sin(effHalf);
          const float x = std::fabs(Dot(tile.dir, frame.right)), y = std::fabs(Dot(tile.dir, frame.up));
          if (x * cosX - z * sinX > sH || y * cosY - z * sinY > sH) continue;
        }
        drawTilePrefix(t, 1.0f);
      }
    }
    else
    {
      const float holeDot = std::clamp(Dot(toHole, frame.forward), -1.0f, 1.0f);
      const bool drawSecondary = std::acos(holeDot) <= fovDiag + m_maxSecondaryAngle + 0.04f;
      const float cosX = 1 / std::sqrt(1 + tanX * tanX), sinX = tanX * cosX;
      const float cosY = 1 / std::sqrt(1 + tanY * tanY), sinY = tanY * cosY;
      for (int second = 0; second <= (drawSecondary ? 1 : 0); ++second)
      {
        glUniform4f(At(m_field, "uPass"), static_cast<float>(second), starGain, m_shadow, 1.0f);
        drawTilePrefix(0, 1.0f);
        for (int t = 1; t < StarTileCount; ++t)
        {
          const StarTile& tile = m_starTiles[t];
          if (tile.count <= 0) continue;
          const float effHalf = tile.halfAngle + std::asin(std::min(drift / tile.minDist, 1.0f)) + 0.025f;
          const float cosTh = std::clamp(Dot(tile.dir, toHole), -1.0f, 1.0f);
          const float theta = std::acos(cosTh);
          const float minTheta = std::max(0.0f, theta - effHalf), maxTheta = std::min(Pi, theta + effHalf);
          const int idxLo = std::clamp(static_cast<int>(std::sqrt(minTheta / Pi) * (ImageCount - 1)), 0, ImageCount - 1);
          const int idxHi = std::clamp(static_cast<int>(std::sqrt(maxTheta / Pi) * (ImageCount - 1)) + 1, 0, ImageCount - 1);
          if (second == 0)
          {
            float maxShift = 0.0f, maxPG = 0.0f;
            for (int i = idxLo; i <= idxHi; ++i)
            {
              if (m_priShift[i] > maxShift) maxShift = m_priShift[i];
              if (m_priGain[i] > maxPG) maxPG = m_priGain[i];
            }
            const float padX = fovX + maxShift + 0.04f, padY = fovY + maxShift + 0.04f;
            if (padX < 1.45f && padY < 1.45f && effHalf < 1.45f)
            {
              const float z = Dot(tile.dir, frame.forward);
              const float sH = std::sin(effHalf);
              const float x = std::fabs(Dot(tile.dir, frame.right)), y = std::fabs(Dot(tile.dir, frame.up));
              if (x * std::cos(padX) - z * std::sin(padX) > sH || y * std::cos(padY) - z * std::sin(padY) > sH) continue;
            }
            drawTilePrefix(t, maxPG);
          }
          else
          {
            float maxSG = 0.0f, minImg = Pi, maxImg = 0.0f;
            for (int i = idxLo; i <= idxHi; ++i)
            {
              if (m_secGain[i] > maxSG) maxSG = m_secGain[i];
              if (m_secAngle[i] < minImg) minImg = m_secAngle[i];
              if (m_secAngle[i] > maxImg) maxImg = m_secAngle[i];
            }
            if (maxSG <= 1e-12f) continue;
            // Frustum-cull opposite-side secondary image cone when tile clears both poles (theta=0 and theta=Pi).
            const float sinTh = std::sin(theta);
            if (sinTh > std::sin(effHalf) + 0.04f)
            {
              const Vec3 perp = Unit(tile.dir - toHole * cosTh);
              const float midImg = 0.5f * (minImg + maxImg);
              const Vec3 secDir = toHole * std::cos(midImg) - perp * std::sin(midImg);
              const float azHalf = std::asin(std::min(std::sin(effHalf) / sinTh, 1.0f));
              const float sinImgMax = (minImg <= 0.5f * Pi && maxImg >= 0.5f * Pi) ? 1.0f : std::max(std::sin(minImg), std::sin(maxImg));
              const float secHalf = 0.5f * (maxImg - minImg) + sinImgMax * azHalf + 0.04f;
              if (secHalf < 1.45f)
              {
                const float z = Dot(secDir, frame.forward);
                if (z < std::cos(std::min(fovDiag + secHalf, Pi))) continue;
                const float sH = std::sin(secHalf);
                const float x = std::fabs(Dot(secDir, frame.right)), y = std::fabs(Dot(secDir, frame.up));
                if (x * cosX - z * sinX > sH || y * cosY - z * sinY > sH) continue;
              }
            }
            drawTilePrefix(t, maxSG);
          }
        }
      }
    }
    glDisableVertexAttribArray(1);
  }

  if (disk)
  {
    // 3. The far half of the jet burst, behind the disk.
    if (jet) beam(-1);

    // 4. The disk over the sky and the stars:
    //    Pass 4a (m_diskBand -> exact lens_disk.frag, writes stencil = 1) draws the tight k=1,2 photon rings and k=0 edges.
    //    Pass 4b (m_diskMesh -> lean 30-line polar annulus, stencil NOTEQUAL 1) draws the smooth k=0 interior with zero
    //    empty sky pixels, zero atan2/log/pow/samplePhase, and hardware early-stencil rejection.
    const bool scissored = m_widest < 1.35f;
    if (!scissored || boxed(hole.direction, std::sin(std::min(m_widest + 0.008f, 1.45f))))
    {
      if (scissored) glEnable(GL_SCISSOR_TEST);
      glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
      const float logFirst = std::log(m_phaseFirst);
      const float spanR = std::max(m_widest - m_shadow, 2.0f * m_phaseFirst);
      const float invLogSpan = 1.0f / (std::log(spanR) - logFirst);
      std::array<float, 16> spots{};
      const int spotCount = std::clamp(hole.spotCount, 0, 4);
      for (int i = 0; i < spotCount; ++i)
      {
        const Spot& spot = hole.spots[i];
        spots[i * 4] = spot.azimuth, spots[i * 4 + 1] = spot.radius, spots[i * 4 + 2] = spot.gain;
        spots[i * 4 + 3] = 1 / (2 * spot.size * spot.size);
      }
      const auto bindDiskCommon = [&](unsigned prog)
      {
        for (int k = 0; k < 2; ++k)
          glUniform4f(At(prog, k ? "uFlow1" : "uFlow0"), hole.flow[k].turns, hole.flow[k].offset, hole.flow[k].weight, hole.flow[k].contrast);
        glUniform4fv(At(prog, "uSpot"), 4, spots.data());
        glUniform1i(At(prog, "uSpots"), spotCount);
        glUniform4f(At(prog, "uDisk"), baked::DiskInner, baked::DiskOuter, baked::NoiseGain, DiskScale);
        glUniform3fv(At(prog, "uTint"), 1, settings.accent.data());
        glUniform2f(At(prog, "uLevel"), hole.activity, frame.fade * hole.disk);
        Bind(At(prog, "uGeo"), 0, GL_TEXTURE_2D, m_geo);
        Bind(At(prog, "uNoise"), 1, GL_TEXTURE_2D, m_noise);
      };
      const float holeDot = std::clamp(Dot(toHole, frame.forward), -1.0f, 1.0f);
      const float holeTilt = std::fabs(Dot(toHole, hole.normal));
      const bool usePolarDisk = m_hasStencil && holeDot > 0.72f && holeTilt > 0.03f && m_diskMeshIndices > 0 && m_diskBandIndices > 0;
      if (usePolarDisk)
      {
        // Align uHoleX so p0(phi=0) = -hole.x: azimuth wraps cleanly only at mesh endpoints aGrid.x = 0 and 1.
        Vec3 seam = hole.x * -1.0f - toHole * Dot(hole.x * -1.0f, toHole);
        Vec3 hx = Dot(seam, seam) > 1e-6f ? Unit(seam) : Unit(Cross(std::fabs(toHole.z) < 0.9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}, toHole));
        float f0 = std::atan2(Dot(toHole, hole.normal), Dot(hx, hole.normal));
        if (f0 <= 0.0f) f0 += Pi;
        if (Dot(hx * std::sin(f0) - toHole * std::cos(f0), hole.x) > 0.0f) hx = hx * -1.0f;
        const Vec3 hy = Cross(toHole, hx);
        // Probe azimuth winding direction just past phi = 0 so endpoints clamp cleanly to (0, 1) or (1, 0).
        const Vec3 eEps = hx * std::cos(0.01f) + hy * std::sin(0.01f);
        float fEps = std::atan2(Dot(toHole, hole.normal), Dot(eEps, hole.normal));
        if (fEps <= 0.0f) fEps += Pi;
        const Vec3 pEps = eEps * std::sin(fEps) - toHole * std::cos(fEps);
        const float azEps = std::atan2(Dot(pEps, hole.y), Dot(pEps, hole.x)) / (2.0f * Pi) + 0.5f;
        const float seamStart = azEps < 0.5f ? 0.0f : 1.0f, seamEnd = 1.0f - seamStart;
        const float fovDiag = std::atan(std::sqrt(tanX * tanX + tanY * tanY));
        const float maxVisLook = std::min(Pi - 0.04f, std::acos(holeDot) + fovDiag + 0.14f);
        const float pxRad = 2.0f * tanY / sceneHeight;
        const float k12Pad = 3.0f * pxRad;
        const float edgePad = 3.0f * pxRad;

        // Pass 4a: exact lens_disk.frag on tight k=1,2 and edge bands (NOTEQUAL 1 prevents overlap double-blending!).
        glEnable(GL_STENCIL_TEST);
        glStencilMask(0xFF);
        glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        looking(m_diskBand);
        glUniformMatrix3fv(At(m_diskBand, "uView"), 1, GL_FALSE, view);
        vec3(m_diskBand, "uHoleX", hx);
        vec3(m_diskBand, "uHoleY", hy);
        vec3(m_diskBand, "uDiskX", hole.x);
        vec3(m_diskBand, "uDiskY", hole.y);
        vec3(m_diskBand, "uDiskN", hole.normal);
        glUniform4f(At(m_diskBand, "uRows"), m_shadow, m_widest, logFirst, invLogSpan);
        glUniform3f(At(m_diskBand, "uWidestK"), m_widestK[0], m_widestK[1], m_widestK[2]);
        glUniform3f(At(m_diskBand, "uBandPad"), k12Pad, edgePad, maxVisLook);
        glUniform2f(At(m_diskBand, "uInvSize"), 2.0f / sceneWidth, 2.0f / sceneHeight);
        bindDiskCommon(m_diskBand);
        Bind(At(m_diskBand, "uPhase"), 2, GL_TEXTURE_2D, m_phase);
        Bind(At(m_diskBand, "uBounds"), 3, GL_TEXTURE_2D, m_bounds);
        glBindBuffer(GL_ARRAY_BUFFER, m_diskBandVbo);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_diskBandIbo);
        // Steep views (holeTilt >= 0.35, e.g. pole & fall) have smooth k=0 inner edges and draw only Band 0 (k=1,2 rings).
        const int bandCount = holeTilt < 0.35f ? m_diskBandIndices : (m_diskBandIndices / 2);
        glDrawElements(GL_TRIANGLES, bandCount, GL_UNSIGNED_SHORT, nullptr);

        // Pass 4b: ultra-lean smooth k=0 polar annulus mesh where stencil != 1.
        glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        glUseProgram(m_diskMesh);
        glUniformMatrix3fv(At(m_diskMesh, "uView"), 1, GL_FALSE, view);
        vec3(m_diskMesh, "uHole", toHole);
        vec3(m_diskMesh, "uHoleX", hx);
        vec3(m_diskMesh, "uHoleY", hy);
        vec3(m_diskMesh, "uDiskX", hole.x);
        vec3(m_diskMesh, "uDiskY", hole.y);
        vec3(m_diskMesh, "uDiskN", hole.normal);
        glUniform4f(At(m_diskMesh, "uFrame"), static_cast<float>(m_camera.radius), static_cast<float>(m_camera.beta),
                    static_cast<float>(m_camera.w), static_cast<float>(m_camera.gamma));
        glUniform4f(At(m_diskMesh, "uRows"), m_shadow, m_widest, logFirst, invLogSpan);
        glUniform4f(At(m_diskMesh, "uMeshCfg"), edgePad * 0.4f, maxVisLook, seamStart, seamEnd);
        bindDiskCommon(m_diskMesh);
        Bind(At(m_diskMesh, "uPhase"), 2, GL_TEXTURE_2D, m_phase);
        Bind(At(m_diskMesh, "uBounds"), 3, GL_TEXTURE_2D, m_bounds);
        glBindBuffer(GL_ARRAY_BUFFER, m_diskMeshVbo);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_diskMeshIbo);
        glDrawElements(GL_TRIANGLES, m_diskMeshIndices, GL_UNSIGNED_SHORT, nullptr);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        glDisable(GL_STENCIL_TEST);
      }
      else
      {
        looking(m_disk);
        vec3(m_disk, "uDiskX", hole.x);
        vec3(m_disk, "uDiskY", hole.y);
        vec3(m_disk, "uDiskN", hole.normal);
        glUniform4f(At(m_disk, "uRows"), m_shadow, m_widest, logFirst, invLogSpan);
        glUniform3f(At(m_disk, "uWidestK"), m_widestK[0], m_widestK[1], m_widestK[2]);
        glUniform2f(At(m_disk, "uInvSize"), 2.0f / sceneWidth, 2.0f / sceneHeight);
        bindDiskCommon(m_disk);
        Bind(At(m_disk, "uPhase"), 2, GL_TEXTURE_2D, m_phase);
        Quad();
      }
      if (scissored) glDisable(GL_SCISSOR_TEST);
    }

    // 5. The near half of the jet burst.
    glBlendFunc(GL_ONE, GL_ONE);
    if (jet) beam(1);
  }

  // 6. The planet and the moons, far globes first. Each globe draws inside the box that holds that globe on the screen.
  const PlanetView& planet = frame.planet;
  if (planet.count > 0)
  {
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    looking(m_globe);
    glUniform4f(At(m_globe, "uSun"), planet.star.x, planet.star.y, planet.star.z, planet.starLight);
    glUniform3fv(At(m_globe, "uSunColour"), 1, SunColour.data());
    Bind(At(m_globe, "uRings"), 1, GL_TEXTURE_2D, m_ringMap);
    glEnable(GL_SCISSOR_TEST);
    for (int i = 0; i < planet.count; ++i)
    {
      const Globe& globe = planet.globes[i];
      if (!boxed(globe.centre, std::max(globe.ringOuter, 1.0f) * 1.02f)) continue;
      Bind(At(m_globe, "uSurface"), 0, GL_TEXTURE_2D, globe.moon ? m_moonMap : m_planetMap);
      vec3(m_globe, "uCentre", globe.centre);
      vec3(m_globe, "uAxis", globe.axis);
      vec3(m_globe, "uPrime", globe.prime);
      glUniform4f(At(m_globe, "uShape"), globe.polar, globe.ringInner, globe.ringOuter, globe.haze);
      glUniform3fv(At(m_globe, "uTint"), 1, globe.tint.data());
      glUniform3f(At(m_globe, "uFade"), frame.fade, std::sqrt(Dot(globe.centre, globe.centre)) * 2 * tanX / sceneWidth, globe.disc);
      Quad();
    }
    glDisable(GL_SCISSOR_TEST);
  }

  // 7. Composite the pre-marched cloud over the scene without leaving m_scene.
  if (hasCloud)
  {
    glEnable(GL_SCISSOR_TEST);
    glScissor(cloudSL, cloudSB, cloudSR - cloudSL, cloudST - cloudSB);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(m_copy);
    Bind(At(m_copy, "uSource"), 0, GL_TEXTURE_2D, m_cloud[0].texture);
    Quad();
    glBindTexture(GL_TEXTURE_2D, 0);
    glDisable(GL_SCISSOR_TEST);
  }

  // 8. The close star: composite pre-rendered quarter-res corona and draw the crisp 1080p disc.
  if (star.disc > 0 && boxed(star.centre, GiantReach))
  {
    if (star.disc >= 0.99f)
    {
      if (hasCorona)
      {
        glEnable(GL_SCISSOR_TEST);
        glScissor(corSL, corSB, corSR - corSL, corST - corSB);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE);
        glUseProgram(m_copy);
        Bind(At(m_copy, "uSource"), 0, GL_TEXTURE_2D, m_glow[0][0].texture);
        Quad();
        glBindTexture(GL_TEXTURE_2D, 0);
      }
      if (boxed(star.centre, 1.06f))
      {
        glEnable(GL_SCISSOR_TEST);
        glEnable(GL_BLEND);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        setupSun(2);
        Quad();
        glBindTexture(GL_TEXTURE_3D, 0);
      }
      glDisable(GL_SCISSOR_TEST);
    }
    else
    {
      glEnable(GL_SCISSOR_TEST);
      glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
      setupSun(0);
      Quad();
      glBindTexture(GL_TEXTURE_3D, 0);
      glDisable(GL_SCISSOR_TEST);
    }
  }

  // 9. Point lights: the story bodies, bent by the hole, and free lights.
  if (frame.pointCount > 0)
  {
    glBindBuffer(GL_ARRAY_BUFFER, m_bodyBuffer);
    glBufferSubData(GL_ARRAY_BUFFER, 0, frame.pointCount * sizeof(Point), frame.points.data());
    points(m_bodyBuffer, frame.pointCount, frame.fade);
  }

  // Discard on-chip stencil/depth attachment before leaving m_scene so tile-based GPUs never flush stencil to DRAM.
  if (disk && m_hasStencil)
  {
    const GLenum drop[2] = {GL_STENCIL_ATTACHMENT, GL_DEPTH_ATTACHMENT};
    glInvalidateFramebuffer(GL_FRAMEBUFFER, m_depthStencil ? 2 : 1, drop);
  }

  // 10. Glow: 4-tap 4x4 downsample directly from m_scene to 480x270 (m_glow[0][1]), then 2x2 chain down to 60x33,
  // independent separable blurs at 480x270 (level 0), 240x135 (level 1 from m_down8), 120x67, and 60x33, combined into m_glow[0][0].
  // Invalidate each scratch FBO before full-screen overwrite so tile-based GPUs skip loading stale tile contents.
  const GLenum colorAttach = GL_COLOR_ATTACHMENT0;
  const auto bindDiscard = [&](const Target& dst)
  {
    glBindFramebuffer(GL_FRAMEBUFFER, dst.buffer);
    glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, &colorAttach);
    glViewport(0, 0, dst.width, dst.height);
  };
  glDisable(GL_BLEND);
  glActiveTexture(GL_TEXTURE0);
  glUseProgram(m_down4);
  bindDiscard(m_glow[0][1]);
  glUniform2f(At(m_down4, "uOffset"), 1.0f / sceneWidth, 1.0f / sceneHeight);
  Bind(At(m_down4, "uSource"), 0, GL_TEXTURE_2D, m_scene.texture);
  Quad();
  glUseProgram(m_copy);
  const auto downsample = [&](unsigned srcTex, const Target& dst)
  {
    bindDiscard(dst);
    Bind(At(m_copy, "uSource"), 0, GL_TEXTURE_2D, srcTex);
    Quad();
  };
  downsample(m_glow[0][1].texture, m_down8);
  downsample(m_down8.texture, m_glow[2][1]);
  downsample(m_glow[2][1].texture, m_glow[3][1]);
  glUseProgram(m_blur);
  glUniform1i(At(m_blur, "uSource"), 0);
  // Subtract downsample box variance (1.15 px at 1/4, 2.3 px at 1/8) so effective blur sigmas match the spec.
  for (int level = 0; level < 4; ++level)
  {
    const Target& across = m_glow[level][0];
    const Target& down = m_glow[level][1];
    const unsigned srcTex = (level == 1) ? m_down8.texture : down.texture;
    const float boxVar = (level == 0) ? (1.15f * 1.15f) : (level == 1 ? (2.3f * 2.3f) : 0.0f);
    const float effSigma = std::sqrt(std::max(Glow[level].sigma * Glow[level].sigma - boxVar, 0.1f));
    const float sigma = effSigma * pixel / Glow[level].scale;
    bindDiscard(across);
    glBindTexture(GL_TEXTURE_2D, srcTex);
    Blur(1.0f / across.width, 0, sigma, 0);
    bindDiscard(down);
    glBindTexture(GL_TEXTURE_2D, across.texture);
    Blur(0, 1.0f / down.height, sigma, 0);
  }
  bindDiscard(m_glow[0][0]);
  glUseProgram(m_glowSum);
  const char* const glowNames[4] = {"uGlow0", "uGlow1", "uGlow2", "uGlow3"};
  for (int level = 0; level < 4; ++level) Bind(At(m_glowSum, glowNames[level]), level, GL_TEXTURE_2D, m_glow[level][1].texture);
  glUniform4f(At(m_glowSum, "uGlow"), Glow[0].weight, Glow[1].weight, Glow[2].weight, Glow[3].weight);
  Quad();

  // 11. The light meter: the mean display light of this frame, for the exposure two frames from now.
  glUseProgram(m_tone);
  Bind(At(m_tone, "uScene"), 0, GL_TEXTURE_2D, m_down8.texture);
  Bind(At(m_tone, "uGlow"), 1, GL_TEXTURE_2D, m_glow[0][0].texture);
  bindDiscard(m_meter);
  glUniform3f(At(m_tone, "uTone"), m_exposure, 0, 1);
  Quad();
  glUseProgram(m_pack);
  Bind(At(m_pack, "uSource"), 0, GL_TEXTURE_2D, m_meter.texture);
  glGenerateMipmap(GL_TEXTURE_2D);
  bindDiscard(m_packed);
  Quad();
  glBindBuffer(GL_PIXEL_PACK_BUFFER, m_reads[slot]);
  glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);

  // 12. Glow, exposure and display curve, scaled to the screen.
  glBindFramebuffer(GL_FRAMEBUFFER, m_screen);
  glViewport(x, y, width, height);
  glUseProgram(m_tone);
  Bind(At(m_tone, "uScene"), 0, GL_TEXTURE_2D, m_scene.texture);
  Bind(At(m_tone, "uGlow"), 1, GL_TEXTURE_2D, m_glow[0][0].texture);
  glUniform3f(At(m_tone, "uTone"), m_exposure, 0, 0);
  Quad();

  // 13. Clock and date.
  glEnable(GL_BLEND);
  DrawClock(frame, settings, clock);

  glDisableVertexAttribArray(0);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  for (int unit = 4; unit >= 0; --unit)
  {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, 0);
  }
  glUseProgram(0);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
  ++m_frames;
  return true;
}
}
