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
#include <tuple>
namespace starlight
{
namespace
{
constexpr int SceneLines = 1080;                 // the scene target has at most this many lines
constexpr int BendCount = 1024, ImageCount = 2048, PhaseHalf = 512;
constexpr int MeterSize = 64;                    // power of two: smallest mipmap level holds the exact mean
constexpr float DiskScale = 1.102f;              // disk light scale: the far view equals the disk maps of version 2.0.0
// Largest light of one star before the hole bends that light. A star that the route passes must not flash; the members
// of the star cluster are the sight of a stop and stand close to the camera there.
constexpr float StarCap = 70, ClusterCap = 900;
// The look of the nebula: light gain, dust strength, and march steps (emission and extinction live in nebula_bricks.bin).
constexpr float NebulaGain = 0.62f, NebulaDust = 16, NebulaSteps = 64;
// The look of the dust of the star cluster: light gain, march steps, and colour of reflected starlight.
constexpr float DustGain = 3.2f, DustSteps = 64;
constexpr float DustShine[3] = {0.26f, 0.46f, 1.0f};
static_assert(sizeof(Lamp) == 4 * sizeof(float), "the lamps go to the dust shader as rows of four numbers");
// The look of the galaxy model: light gain (the band of the model then equals the sky map at the place of the Sun),
// dust strength, height of the star layer in kiloparsecs, march steps of a flat ray, height levels of a steep ray.
constexpr float GalaxyGain = 0.0018f, GalaxyDust = 1, GalaxyHeight = 0.11f, GalaxySteps = 112, GalaxyLevels = 20;
static_assert(sizeof(Point) == 8 * sizeof(float), "the file of the far galaxies holds rows in the layout of Point");
// A cloud march takes few steps and shifts the steps from pixel to pixel. Without a blur that shift shows as a weave
// in the cloud. Sigma of the blur in pixels of the cloud target.
constexpr float CloudBlur = 0.8f;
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
constexpr GlowLevel Glow[4] = {{4, 3.7f, 0.10f}, {4, 15.75f, 0.05f}, {16, 52.5f, 0.03f}, {32, 147.0f, 0.012f}};
constexpr int SkyMeshCols = 192, SkyMeshRows = 64;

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
  m_disk = Program(shader::ScreenVert, shader::LensDiskFrag);
  m_beam = Program(shader::ScreenVert, shader::BeamFrag);
  m_globe = Program(shader::ScreenVert, shader::PlanetFrag);
  m_nebula = Program(shader::ScreenVert, shader::NebulaFrag);
  m_dust = Program(shader::ScreenVert, shader::DustFrag);
  m_galaxy = Program(shader::ScreenVert, shader::GalaxyFrag);
  m_copy = Program(shader::ScreenVert, shader::CopyFrag);
  m_down4 = Program(shader::ScreenVert, shader::Downsample4Frag);
  m_sun = Program(shader::ScreenVert, shader::SunFrag);
  m_blur = Program(shader::ScreenVert, shader::BlurFrag);
  m_glowSum = Program(shader::ScreenVert, shader::GlowSumFrag);
  m_tone = Program(shader::ScreenVert, shader::ToneFrag);
  m_pack = Program(shader::ScreenVert, shader::PackFrag);
  m_glyph = Program(shader::GlyphVert, shader::GlyphFrag);
  const float quad[] = {-1, -1, 1, -1, -1, 1, 1, 1};
  unsigned buffers[9];
  glGenBuffers(9, buffers);
  m_quadBuffer = buffers[0], m_starBuffer = buffers[1], m_bodyBuffer = buffers[2], m_textBuffer = buffers[3];
  m_reads[0] = buffers[4], m_reads[1] = buffers[5], m_farBuffer = buffers[6];
  m_skyMeshVbo = buffers[7], m_skyMeshIbo = buffers[8];
  glBindBuffer(GL_ARRAY_BUFFER, m_quadBuffer);
  glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
  {
    std::vector<float> verts;
    verts.reserve(static_cast<size_t>(SkyMeshCols + 1) * (SkyMeshRows + 1) * 2);
    for (int r = 0; r <= SkyMeshRows; ++r)
    {
      const float v = static_cast<float>(r) / SkyMeshRows;
      for (int c = 0; c <= SkyMeshCols; ++c)
      {
        verts.push_back(static_cast<float>(c) / SkyMeshCols);
        verts.push_back(v);
      }
    }
    std::vector<unsigned short> idx;
    idx.reserve(static_cast<size_t>(SkyMeshCols) * SkyMeshRows * 6);
    const int stride = SkyMeshCols + 1;
    for (int r = 0; r < SkyMeshRows; ++r)
      for (int c = 0; c < SkyMeshCols; ++c)
      {
        const unsigned short a = static_cast<unsigned short>(r * stride + c);
        const unsigned short b = static_cast<unsigned short>(a + 1);
        const unsigned short d = static_cast<unsigned short>(a + stride);
        const unsigned short e = static_cast<unsigned short>(d + 1);
        idx.insert(idx.end(), {a, b, d, b, e, d});
      }
    m_skyMeshIndices = static_cast<int>(idx.size());
    glBindBuffer(GL_ARRAY_BUFFER, m_skyMeshVbo);
    glBufferData(GL_ARRAY_BUFFER, verts.size() * sizeof(float), verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_skyMeshIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(unsigned short), idx.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
  }
  // Scan max luminosity at 10 pc per spatial bucket once at startup for CPU brightness and secondary cone culling.
  m_bucketPeak.assign(baked::BucketCount, 0.0f);
  for (int i = 0; i < baked::BucketCount; ++i)
  {
    const baked::StarBucket& b = baked::StarBuckets[i];
    float peakMax = 0.0f;
    for (int k = 0; k < b.count; ++k)
    {
      float peak10 = 0.0f;
      std::memcpy(&peak10, stars.data() + static_cast<size_t>(b.start + k) * baked::StarStride + 3 * sizeof(float), sizeof(float));
      if (peak10 > peakMax) peakMax = peak10;
    }
    m_bucketPeak[i] = peakMax;
  }
  // The star file holds the vertex layout of the star shader: place, light at 10 parsecs, colour. Brightest star first.
  glBindBuffer(GL_ARRAY_BUFFER, m_starBuffer);
  glBufferData(GL_ARRAY_BUFFER, stars.size(), stars.data(), GL_STATIC_DRAW);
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
  const unsigned buffers[] = {m_quadBuffer, m_skyMeshVbo, m_skyMeshIbo, m_starBuffer, m_bodyBuffer, m_textBuffer, m_farBuffer, m_reads[0], m_reads[1]};
  const unsigned textures[] = {m_cube, m_noise, m_atlas, m_bend, m_images, m_geo, m_phase, m_planetMap, m_ringMap, m_moonMap,
                               m_clouds, m_nebulaInd, m_nebulaBricks, m_clusterInd, m_clusterBricks, m_map};
  glDeleteBuffers(9, buffers);
  glDeleteTextures(16, textures);
  m_uniforms.clear();
  m_clockKey.clear();
  m_bucketPeak.clear();
  m_secGain.clear();
  const auto drop = [](Target& target)
  {
    if (target.buffer) glDeleteFramebuffers(1, &target.buffer);
    if (target.texture) glDeleteTextures(1, &target.texture);
    target = Target{};
  };
  drop(m_scene), drop(m_cloud[0]), drop(m_cloud[1]), drop(m_down8), drop(m_meter), drop(m_packed);
  for (auto& level : m_glow)
    for (Target& target : level) drop(target);
  for (unsigned* program : {&m_sky, &m_skyMesh, &m_skyPlain, &m_field, &m_fieldPlain, &m_points, &m_disk, &m_beam, &m_globe, &m_nebula, &m_dust, &m_copy, &m_down4, &m_sun, &m_blur, &m_glowSum, &m_tone, &m_pack, &m_glyph, &m_galaxy})
  {
    if (*program) glDeleteProgram(*program);
    *program = 0;
  }
  m_quadBuffer = m_skyMeshVbo = m_skyMeshIbo = m_starBuffer = m_bodyBuffer = m_textBuffer = m_farBuffer = m_reads[0] = m_reads[1] = 0;
  m_skyMeshIndices = 0;
  m_cube = m_noise = m_atlas = m_bend = m_images = m_geo = m_phase = m_planetMap = m_ringMap = m_moonMap = 0;
  m_clouds = m_nebulaInd = m_nebulaBricks = m_clusterInd = m_clusterBricks = m_map = 0;
  m_tableRadius = m_tableSpeed = m_phaseRadius = m_phaseSpeed = 0;
  m_exposure = 1, m_mean = 0, m_frames = 0;
  m_ready = false;
}

// The light path tables for the camera of this frame. The tables stay while the camera state stays.
void Renderer::Lens(const HoleView& hole)
{
  const bool needBend = hole.radius != m_tableRadius || hole.speed != m_tableSpeed;
  const bool needPhase = hole.disk > 0 && (hole.radius != m_phaseRadius || hole.speed != m_phaseSpeed);
  if (!needBend && !needPhase) return;
  const CameraState camera = Moving(hole.radius, hole.speed);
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
    m_secGain.resize(ImageCount);
    for (int i = 0; i < ImageCount; ++i)
    {
      const float t = static_cast<float>(i) / (ImageCount - 1), source = Pi * t * t;
      maxShift = std::max(maxShift, std::fabs(images[i * 4] - source));
      maxSec = std::max(maxSec, images[i * 4 + 2]);
      m_secGain[i] = images[i * 4 + 3];
    }
    // Suffix maximum so a bucket at minimum source angle bin `idx` gets an exact upper bound on secondary gain.
    for (int i = ImageCount - 2; i >= 0; --i) m_secGain[i] = std::max(m_secGain[i], m_secGain[i + 1]);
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
    // Conservative per-crossing upper look-angle bounds for k = 0, 1, 2 (skips k = 1, 2 on empty outer pixels).
    m_widestK[0] = m_widest;
    m_widestK[1] = m_shadow + 0.02f;
    m_widestK[2] = m_shadow + 0.02f;
    const double spanR = std::max(phase.widest - phase.shadow, 2.0 * phase.first);
    const double ratio = spanR / phase.first;
    for (int i = 0; i < PhaseHalf; ++i)
    {
      const float* row = phase.data.data() + (PhaseHalf + i) * 4;
      if (row[2] < 0.0f) continue;
      const double t = static_cast<double>(i) / (PhaseHalf - 1);
      const float look = static_cast<float>(phase.shadow + phase.first * std::pow(ratio, t));
      const float turn = row[0], offset = row[1];
      if (turn > std::max(0.0f, offset + Pi)) m_widestK[1] = std::max(m_widestK[1], look + 0.02f);
      if (turn > std::max(0.0f, offset + 2.0f * Pi)) m_widestK[2] = std::max(m_widestK[2], look + 0.02f);
    }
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
    for (Target& target : m_cloud) complete = Float(target, std::max(sceneWidth / 2, 1), std::max(sceneHeight / 2, 1), false, TargetFormat::Rgba16f) && complete;
    complete = Float(m_down8, std::max(sceneWidth / 8, 1), std::max(sceneHeight / 8, 1), false, TargetFormat::Rgba16f) && complete;
    for (int level = 0; level < 4; ++level)
      for (int slotIdx = 0; slotIdx < 2; ++slotIdx)
      {
        const TargetFormat fmt = (level == 0 && slotIdx == 0) ? TargetFormat::Rgba16f : (level < 2 ? TargetFormat::R11f : TargetFormat::Rgba16f);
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
  const auto beam = [&](float half)
  {
    looking(m_beam);
    vec3(m_beam, "uHolePlace", hole.direction * static_cast<float>(hole.radius));
    vec3(m_beam, "uAxis", hole.normal);
    glUniform3fv(At(m_beam, "uTint"), 1, settings.accent2.data());
    glUniform4f(At(m_beam, "uBurst"), hole.jet, hole.jetFront, half, frame.fade);
    Quad();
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
        looking(m_dust);
        vec3(m_dust, "uEye", cluster.eye);
        glUniform4fv(At(m_dust, "uLamp"), cluster.lamps, reinterpret_cast<const float*>(cluster.lamp.data()));
        glUniform1i(At(m_dust, "uLamps"), cluster.lamps);
        glUniform4f(At(m_dust, "uLook"), DustGain * frame.fade * cluster.share, 0.0f, 0.0f, DustSteps);
        glUniform3fv(At(m_dust, "uShine"), 1, DustShine);
        glUniform4f(At(m_dust, "uAtlas"), baked::ClusterHalf, 1.0f / baked::ClusterAtlas[0], 1.0f / baked::ClusterAtlas[1], 1.0f / baked::ClusterAtlas[2]);
        Bind(At(m_dust, "uInd"), 0, GL_TEXTURE_3D, m_clusterInd);
        Bind(At(m_dust, "uBricks"), 1, GL_TEXTURE_3D, m_clusterBricks);
      }
      Quad();
      glActiveTexture(GL_TEXTURE1);
      glBindTexture(GL_TEXTURE_3D, 0);
      glActiveTexture(GL_TEXTURE0);
      glBindTexture(GL_TEXTURE_3D, 0);
      glUseProgram(m_blur);
      glBindFramebuffer(GL_FRAMEBUFFER, m_cloud[1].buffer);
      glScissor(bl, cb, br - bl, ct - cb);
      Bind(At(m_blur, "uSource"), 0, GL_TEXTURE_2D, m_cloud[0].texture);
      Blur(1.0f / cw, 0, CloudBlur, 0);
      glBindFramebuffer(GL_FRAMEBUFFER, m_cloud[0].buffer);
      glScissor(bl, bb, br - bl, bt - bb);
      glBindTexture(GL_TEXTURE_2D, m_cloud[1].texture);
      Blur(0, 1.0f / ch, CloudBlur, 0);
      glDisable(GL_SCISSOR_TEST);
      cloudSL = std::max(0, bl * 2 - 2), cloudSB = std::max(0, bb * 2 - 2);
      cloudSR = std::min(sceneWidth, br * 2 + 2), cloudST = std::min(sceneHeight, bt * 2 + 2);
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
    const Target& corona = m_glow[1][0];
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
  glClearColor(0, 0, 0, 1);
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

  // Outside the star layer of the galaxy: the far galaxies, then the model of the galaxy over the sky.
  const GalaxyView& galaxy = frame.galaxy;
  glEnable(GL_BLEND);
  if (galaxy.far > 0) points(m_farBuffer, baked::FarGalaxies, frame.fade * galaxy.far);
  if (galaxy.gain > 0)
  {
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    looking(m_galaxy);
    // Column-major: galactic direction = (x, y, z) . sky direction
    const float axes[9] = {galaxy.x.x, galaxy.y.x, galaxy.z.x, galaxy.x.y, galaxy.y.y, galaxy.z.y, galaxy.x.z, galaxy.y.z, galaxy.z.z};
    glUniformMatrix3fv(At(m_galaxy, "uGalactic"), 1, GL_FALSE, axes);
    vec3(m_galaxy, "uEye", galaxy.eye);
    glUniform4f(At(m_galaxy, "uMapPlace"), baked::GalaxySun[0], baked::GalaxySun[1], 1 / baked::GalaxyWidth, baked::GalaxyMap / baked::GalaxyWidth);
    glUniform4f(At(m_galaxy, "uLook"), GalaxyGain * frame.fade * galaxy.gain, GalaxyDust, GalaxyHeight, GalaxySteps);
    glUniform2f(At(m_galaxy, "uDetail"), GalaxyLevels, 2 * tanY / sceneHeight);
    Bind(At(m_galaxy, "uMap"), 0, GL_TEXTURE_2D, m_map);
    Quad();
    glBindTexture(GL_TEXTURE_2D, 0);
  }

  // 2. The stars, each at a place in space, as additive points. Spatial buckets allow conservative frustum culling
  // on unlensed frames using a dedicated unlensed shader, while Quiet sky draws each bucket's exact top-25% share.
  if (frame.stars > 0 && frame.fade > 0)
  {
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    const unsigned starProg = lens ? m_field : m_fieldPlain;
    glUseProgram(starProg);
    vec3(starProg, "uEye", frame.eye);
    glUniform3f(At(starProg, "uCap"), StarCap, ClusterCap, static_cast<float>(baked::ClusterMembers));
    glUniform2f(At(starProg, "uHide"), static_cast<float>(baked::Supergiant), frame.star.disc);
    if (lens) Bind(At(m_field, "uImages"), 0, GL_TEXTURE_2D, m_images);
    glEnableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, m_starBuffer);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, baked::StarStride, nullptr);
    glVertexAttribPointer(1, 3, GL_UNSIGNED_SHORT, GL_TRUE, baked::StarStride, reinterpret_cast<void*>(4 * sizeof(float)));
    glUniformMatrix3fv(At(starProg, "uView"), 1, GL_FALSE, view);
    if (lens) vec3(m_field, "uHole", toHole);
    glUniform1f(At(starProg, "uPixel"), pixel);
    const float starGain = frame.fade * frame.stars;
    if (!lens)
    {
      const float cosX = 1 / std::sqrt(1 + tanX * tanX), sinX = tanX * cosX;
      const float cosY = 1 / std::sqrt(1 + tanY * tanY), sinY = tanY * cosY;
      glUniform4f(At(m_fieldPlain, "uPass"), 0.0f, starGain, 0.0f, 0.0f);
      for (int i = 0; i < baked::BucketCount; ++i)
      {
        const baked::StarBucket& b = baked::StarBuckets[i];
        const int drawCount = settings.deep ? b.count : b.quietCount;
        if (drawCount <= 0) continue;
        const Vec3 p{b.cx - frame.eye.x, b.cy - frame.eye.y, b.cz - frame.eye.z};
        const float z = Dot(p, frame.forward);
        const float pad = b.radius + 0.03f * std::max(z, 0.0f);
        if (z + pad <= 0) continue;
        const float x = std::fabs(Dot(p, frame.right)), y = std::fabs(Dot(p, frame.up));
        if (x * cosX - z * sinX > pad || y * cosY - z * sinY > pad) continue;
        const float minDist = std::max(std::sqrt(Dot(p, p)) - b.radius, 0.5f);
        const float cap = (i == 0) ? ClusterCap : StarCap;
        if (std::min(m_bucketPeak[i] * 100.0f / (minDist * minDist), cap) * starGain <= 1.5e-4f) continue;
        glDrawArrays(GL_POINTS, b.start, drawCount);
      }
    }
    else
    {
      // Primary pass: conservative frustum cull expanded by max lensing deflection when deflection fits inside a cone.
      const float fovX = std::atan(tanX), fovY = std::atan(tanY), fovDiag = std::atan(std::sqrt(tanX * tanX + tanY * tanY));
      const float padX = fovX + m_maxPrimaryShift + 0.04f, padY = fovY + m_maxPrimaryShift + 0.04f;
      const bool cullPrimary = padX < 1.35f && padY < 1.35f;
      const float cosPX = std::cos(padX), sinPX = std::sin(padX), cosPY = std::cos(padY), sinPY = std::sin(padY);
      const float holeDot = std::clamp(Dot(toHole, frame.forward), -1.0f, 1.0f);
      const bool drawSecondary = std::acos(holeDot) <= fovDiag + m_maxSecondaryAngle + 0.04f;
      for (int second = 0; second <= (drawSecondary ? 1 : 0); ++second)
      {
        glUniform4f(At(m_field, "uPass"), static_cast<float>(second), starGain, m_shadow, 1.0f);
        if (second == 0 && cullPrimary)
        {
          for (int i = 0; i < baked::BucketCount; ++i)
          {
            const baked::StarBucket& b = baked::StarBuckets[i];
            const int drawCount = settings.deep ? b.count : b.quietCount;
            if (drawCount <= 0) continue;
            const Vec3 p{b.cx - frame.eye.x, b.cy - frame.eye.y, b.cz - frame.eye.z};
            const float z = Dot(p, frame.forward);
            if (z + b.radius <= 0 && std::fabs(Dot(p, frame.right)) * cosPX - z * sinPX > b.radius) continue;
            const float x = std::fabs(Dot(p, frame.right)), y = std::fabs(Dot(p, frame.up));
            if (x * cosPX - z * sinPX > b.radius || y * cosPY - z * sinPY > b.radius) continue;
            glDrawArrays(GL_POINTS, b.start, drawCount);
          }
        }
        else if (second == 1 && !m_secGain.empty())
        {
          for (int i = 0; i < baked::BucketCount; ++i)
          {
            const baked::StarBucket& b = baked::StarBuckets[i];
            const int drawCount = settings.deep ? b.count : b.quietCount;
            if (drawCount <= 0) continue;
            const Vec3 p{b.cx - frame.eye.x, b.cy - frame.eye.y, b.cz - frame.eye.z};
            const float dist = std::sqrt(Dot(p, p));
            const float minDist = std::max(dist - b.radius, 0.5f);
            const float cap = (i == 0) ? ClusterCap : StarCap;
            const float maxLight = std::min(m_bucketPeak[i] * 100.0f / (minDist * minDist), cap) * starGain;
            float minAngle = 0.0f;
            if (dist > b.radius)
            {
              const float cAngle = std::acos(std::clamp(Dot(p, toHole) / dist, -1.0f, 1.0f));
              const float angularR = std::asin(std::clamp(b.radius / dist, 0.0f, 1.0f));
              minAngle = std::max(0.0f, cAngle - angularR - 0.02f);
            }
            const int idx = std::clamp(static_cast<int>(std::sqrt(minAngle / Pi) * (ImageCount - 1)), 0, ImageCount - 1);
            if (maxLight * m_secGain[idx] <= 1.5e-4f) continue;
            glDrawArrays(GL_POINTS, b.start, drawCount);
          }
        }
        else if (settings.deep)
          glDrawArrays(GL_POINTS, 0, baked::Stars);
        else
          for (int i = 0; i < baked::BucketCount; ++i)
            if (baked::StarBuckets[i].quietCount > 0) glDrawArrays(GL_POINTS, baked::StarBuckets[i].start, baked::StarBuckets[i].quietCount);
      }
    }
    glDisableVertexAttribArray(1);
  }

  if (disk)
  {
    // 3. The far half of the jet burst, behind the disk.
    if (jet) beam(-1);

    // 4. The disk over the sky and the stars. Conservative lensed scissor box clips far-disk views.
    const bool scissored = m_widest < 1.35f;
    if (!scissored || boxed(hole.direction, std::sin(std::min(m_widest + 0.008f, 1.45f))))
    {
      if (scissored) glEnable(GL_SCISSOR_TEST);
      glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
      looking(m_disk);
      vec3(m_disk, "uDiskX", hole.x);
      vec3(m_disk, "uDiskY", hole.y);
      vec3(m_disk, "uDiskN", hole.normal);
      const float logFirst = std::log(m_phaseFirst);
      const float spanR = std::max(m_widest - m_shadow, 2.0f * m_phaseFirst);
      glUniform4f(At(m_disk, "uRows"), m_shadow, m_widest, logFirst, 1.0f / (std::log(spanR) - logFirst));
      glUniform3f(At(m_disk, "uWidestK"), m_widestK[0], m_widestK[1], m_widestK[2]);
      for (int k = 0; k < 2; ++k)
        glUniform4f(At(m_disk, k ? "uFlow1" : "uFlow0"), hole.flow[k].turns, hole.flow[k].offset, hole.flow[k].weight, hole.flow[k].contrast);
      std::array<float, 16> spots{};
      const int spotCount = std::clamp(hole.spotCount, 0, 4);
      for (int i = 0; i < spotCount; ++i)
      {
        const Spot& spot = hole.spots[i];
        spots[i * 4] = spot.azimuth, spots[i * 4 + 1] = spot.radius, spots[i * 4 + 2] = spot.gain;
        spots[i * 4 + 3] = 1 / (2 * spot.size * spot.size);
      }
      glUniform4fv(At(m_disk, "uSpot"), 4, spots.data());
      glUniform1i(At(m_disk, "uSpots"), spotCount);
      glUniform4f(At(m_disk, "uDisk"), baked::DiskInner, baked::DiskOuter, baked::NoiseGain, DiskScale);
      glUniform3fv(At(m_disk, "uTint"), 1, settings.accent.data());
      glUniform2f(At(m_disk, "uLevel"), hole.activity, frame.fade * hole.disk);
      Bind(At(m_disk, "uGeo"), 0, GL_TEXTURE_2D, m_geo);
      Bind(At(m_disk, "uNoise"), 1, GL_TEXTURE_2D, m_noise);
      Bind(At(m_disk, "uPhase"), 2, GL_TEXTURE_2D, m_phase);
      Quad();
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
        Bind(At(m_copy, "uSource"), 0, GL_TEXTURE_2D, m_glow[1][0].texture);
        Quad();
        glBindTexture(GL_TEXTURE_2D, 0);
      }
      if (boxed(star.centre, 1.15f))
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

  // 10. Glow: 4-tap 4x4 downsample directly from m_scene to 480x270 (no 960x540 intermediate pass!), then 2x2 chain
  // down to 60x33, independent separable blurs at 480x270..60x33, and 480x270 glow combine into m_glow[0][0].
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
  bindDiscard(m_glow[1][1]);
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
  downsample(m_glow[1][1].texture, m_down8);
  downsample(m_down8.texture, m_glow[2][1]);
  downsample(m_glow[2][1].texture, m_glow[3][1]);
  glUseProgram(m_blur);
  glUniform1i(At(m_blur, "uSource"), 0);
  // Level 0 reads unblurred 480x270 m_glow[1][1] before Level 1 blurs m_glow[1][1] in place.
  // Subtract the 4x4 box downsample variance (sigma_box ~ 1.15 px) so total blur matches sigma = 3.7 px.
  for (int level = 0; level < 4; ++level)
  {
    const Target& across = m_glow[level][0];
    const Target& down = m_glow[level][1];
    const unsigned srcTex = (level == 0) ? m_glow[1][1].texture : down.texture;
    const float effSigma = (level == 0) ? std::sqrt(std::max(Glow[0].sigma * Glow[0].sigma - 1.15f * 1.15f, 0.1f)) : Glow[level].sigma;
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
  // Reads unblurred 1/8-scale m_down8 (exact 8x8 box average matching mip 3 of m_scene) plus combined glow.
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
