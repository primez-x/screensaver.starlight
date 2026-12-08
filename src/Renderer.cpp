#include "Renderer.h"
#include "Baked.h"
#include "Shaders.h"
#include <GLES3/gl3.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <fstream>
namespace starlight
{
namespace
{
constexpr int Segments = 256;
constexpr int SceneHeight = 1080;
constexpr float SoftLimit = 2;           // lights softer than this many pixels draw into the scene target
constexpr int CellGrid = 8;              // sky cells per cube face edge
// Cube face and cell of a direction.
int CellOf(const float* d)
{
  const float ax = std::fabs(d[0]), ay = std::fabs(d[1]), az = std::fabs(d[2]);
  const int axis = ax >= ay && ax >= az ? 0 : ay >= az ? 1 : 2;
  const float major = d[axis], u = d[(axis + 1) % 3] / std::fabs(major), v = d[(axis + 2) % 3] / std::fabs(major);
  const auto slot = [](float t) { return std::clamp(static_cast<int>((t + 1) * 0.5f * CellGrid), 0, CellGrid - 1); };
  return ((axis * 2 + (major < 0)) * CellGrid + slot(v)) * CellGrid + slot(u);
}
constexpr float HalfWidth = baked::MapWidth / baked::MapScale / 2, HalfHeight = baked::MapHeight / baked::MapScale / 2;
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
  std::ifstream file(path, std::ios::binary);
  unsigned header[4] = {};
  data.resize(bytes);
  if (!file.read(reinterpret_cast<char*>(header), sizeof(header)) || header[0] != baked::Magic
      || std::memcmp(header + 1, expect, 3 * sizeof(unsigned)) != 0
      || !file.read(reinterpret_cast<char*>(data.data()), bytes) || file.peek() != std::ifstream::traits_type::eof())
  {
    m_error = "invalid data file " + path;
    return false;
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
  const bool filtered = internal != GL_RGBA32F;
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mips ? GL_LINEAR_MIPMAP_LINEAR : filtered ? GL_LINEAR : GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filtered ? GL_LINEAR : GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  if (mips) glGenerateMipmap(GL_TEXTURE_2D);
  return texture;
}

bool Renderer::Init(const std::string& dataFolder)
{
  Release();
  m_error.clear();
  std::vector<unsigned char> lens, stars, sky, order0, order1, extra, noise, atlas;
  unsigned atlasHeader[3] = {baked::AtlasWidth, baked::AtlasHeight, 1};
  unsigned lensHeader[3] = {baked::Rings, baked::Lut, 0}, starHeader[3] = {baked::Stars, 6, 0};
  unsigned skyHeader[3] = {baked::Face, baked::Face, 3}, mapHeader[3] = {baked::MapWidth, baked::MapHeight, 4};
  unsigned noiseHeader[3] = {baked::NoiseWidth, baked::NoiseHeight, 1};
  const size_t mapPixels = static_cast<size_t>(baked::MapWidth) * baked::MapHeight;
  if (!Load(dataFolder + "lens.bin", lensHeader, lens, (baked::Rings * 2 + baked::Lut * 4) * sizeof(float))
      || !Load(dataFolder + "stars.bin", starHeader, stars, static_cast<size_t>(baked::Stars) * 6 * sizeof(float))
      || !Load(dataFolder + "sky.bin", skyHeader, sky, static_cast<size_t>(6) * baked::Face * baked::Face * 3)
      || !Load(dataFolder + "disk0.bin", mapHeader, order0, mapPixels * 8)
      || !Load(dataFolder + "disk1.bin", mapHeader, order1, mapPixels * 8)
      || !Load(dataFolder + "disk2.bin", mapHeader, extra, mapPixels * 4)
      || !Load(dataFolder + "noise.bin", noiseHeader, noise, static_cast<size_t>(baked::NoiseWidth) * baked::NoiseHeight)
      || !Load(dataFolder + "glyphs.bin", atlasHeader, atlas, static_cast<size_t>(baked::AtlasWidth) * baked::AtlasHeight))
    return false;
  m_sky = Program(shader::SkyVertex, shader::SkyFragment);
  m_star = Program(shader::StarVertex, shader::StarFragment);
  m_disk = Program(shader::DiskVertex, shader::DiskFragment);
  m_jet = Program(shader::JetVertex, shader::JetFragment);
  m_glyph = Program(shader::GlyphVertex, shader::GlyphFragment);
  m_present = Program(shader::PresentVertex, shader::PresentFragment);
  if (!m_error.empty())
  {
    Release();
    return false;
  }
  // Sky mesh: one ring of vertices per baked (theta, beta) pair.
  const float* rings = reinterpret_cast<const float*>(lens.data());
  std::vector<float> mesh;
  mesh.reserve(static_cast<size_t>(baked::Rings) * (Segments + 1) * 6);
  for (int i = 0; i < baked::Rings; ++i)
    for (int j = 0; j <= Segments; ++j)
    {
      const float turn = 6.2831853f * j / Segments;
      mesh.insert(mesh.end(), {std::cos(rings[i * 2]), std::sin(rings[i * 2]), std::cos(rings[i * 2 + 1]),
                               std::sin(rings[i * 2 + 1]), std::cos(turn), std::sin(turn)});
    }
  std::vector<unsigned> index;
  index.reserve(static_cast<size_t>(baked::Rings - 1) * Segments * 6);
  for (unsigned i = 0; i + 1 < static_cast<unsigned>(baked::Rings); ++i)
    for (unsigned j = 0; j < Segments; ++j)
    {
      const unsigned a = i * (Segments + 1) + j, b = a + Segments + 1;
      index.insert(index.end(), {a, b, a + 1, a + 1, b, b + 1});
    }
  m_meshCount = static_cast<int>(index.size());
  const float quad[] = {-1, -1, 1, -1, -1, 1, 1, 1};
  unsigned buffers[6];
  glGenBuffers(6, buffers);
  m_meshBuffer = buffers[0], m_meshIndex = buffers[1], m_starBuffer = buffers[2], m_quadBuffer = buffers[3];
  m_bodyBuffer = buffers[4], m_textBuffer = buffers[5];
  glBindBuffer(GL_ARRAY_BUFFER, m_bodyBuffer);
  glBufferData(GL_ARRAY_BUFFER, MaxBodies * sizeof(Point), nullptr, GL_STREAM_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, m_meshBuffer);
  glBufferData(GL_ARRAY_BUFFER, mesh.size() * sizeof(float), mesh.data(), GL_STATIC_DRAW);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_meshIndex);
  glBufferData(GL_ELEMENT_ARRAY_BUFFER, index.size() * sizeof(unsigned), index.data(), GL_STATIC_DRAW);
  // Catalogue stars become (direction, far-sky lens marker, light), grouped by sky cell.
  // The file lists the brightest star first, and the grouping keeps that order inside a cell.
  const float* star = reinterpret_cast<const float*>(stars.data());
  m_cells.assign(6 * CellGrid * CellGrid, Cell{});
  for (int i = 0; i < baked::Stars; ++i)
  {
    Cell& cell = m_cells[CellOf(star + i * 6)];
    ++cell.count;
    cell.bright += i < baked::Stars / 4;
    cell.centre = cell.centre + Vec3{star[i * 6], star[i * 6 + 1], star[i * 6 + 2]};
  }
  int first = 0;
  for (Cell& cell : m_cells)
  {
    cell.first = first;
    first += cell.count;
    cell.centre = cell.count ? Unit(cell.centre) : Vec3{0, 0, 1};
    cell.count = 0;
  }
  std::vector<float> points(static_cast<size_t>(baked::Stars) * 7);
  for (int i = 0; i < baked::Stars; ++i)
  {
    Cell& cell = m_cells[CellOf(star + i * 6)];
    float* out = &points[static_cast<size_t>(cell.first + cell.count++) * 7];
    std::memcpy(out, star + i * 6, 3 * sizeof(float));
    out[3] = -1;
    std::memcpy(out + 4, star + i * 6 + 3, 3 * sizeof(float));
    cell.radius = std::max(cell.radius, std::acos(std::clamp(Dot(cell.centre, {out[0], out[1], out[2]}), -1.0f, 1.0f)));
  }
  glBindBuffer(GL_ARRAY_BUFFER, m_starBuffer);
  glBufferData(GL_ARRAY_BUFFER, points.size() * sizeof(float), points.data(), GL_STATIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, m_quadBuffer);
  glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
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
  m_lens = Texture2D(GL_RGBA32F, baked::Lut, 1, GL_RGBA, GL_FLOAT, rings + baked::Rings * 2, false, false);
  m_order0 = Texture2D(GL_RGBA16F, baked::MapWidth, baked::MapHeight, GL_RGBA, GL_HALF_FLOAT, order0.data(), false, false);
  m_order1 = Texture2D(GL_RGBA16F, baked::MapWidth, baked::MapHeight, GL_RGBA, GL_HALF_FLOAT, order1.data(), false, false);
  m_extra = Texture2D(GL_RGBA8, baked::MapWidth, baked::MapHeight, GL_RGBA, GL_UNSIGNED_BYTE, extra.data(), false, false);
  m_noise = Texture2D(GL_R8, baked::NoiseWidth, baked::NoiseHeight, GL_RED, GL_UNSIGNED_BYTE, noise.data(), true, true);
  m_atlas = Texture2D(GL_R8, baked::AtlasWidth, baked::AtlasHeight, GL_RED, GL_UNSIGNED_BYTE, atlas.data(), true, false);
  glBindTexture(GL_TEXTURE_2D, 0);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glGetIntegerv(GL_FRAMEBUFFER_BINDING, &m_screen);
  m_ready = true;
  return true;
}

void Renderer::Release()
{
  const unsigned buffers[] = {m_meshBuffer, m_meshIndex, m_starBuffer, m_quadBuffer, m_bodyBuffer, m_textBuffer};
  const unsigned textures[] = {m_cube, m_lens, m_order0, m_order1, m_extra, m_noise, m_atlas};
  glDeleteBuffers(6, buffers);
  glDeleteTextures(7, textures);
  m_uniforms.clear();
  if (m_target) glDeleteFramebuffers(1, &m_target);
  if (m_targetTexture) glDeleteTextures(1, &m_targetTexture);
  m_target = m_targetTexture = 0;
  m_targetWidth = m_targetHeight = 0;
  for (unsigned* program : {&m_sky, &m_star, &m_disk, &m_jet, &m_glyph, &m_present})
  {
    if (*program) glDeleteProgram(*program);
    *program = 0;
  }
  m_meshBuffer = m_meshIndex = m_starBuffer = m_quadBuffer = m_bodyBuffer = m_textBuffer = 0;
  m_cube = m_lens = m_order0 = m_order1 = m_extra = m_noise = m_atlas = 0;
  m_ready = false;
}

void Renderer::Draw(const Frame& frame, const Settings& settings, const ClockText& clock, int x, int y, int width, int height)
{
  if (!m_ready || width <= 0 || height <= 0) return;
  // The sky and the disk draw into a target of at most SceneHeight lines. A 4K GUI then shades
  // a quarter of the screen pixels there; stars and clock stay sharp at screen resolution.
  const int sceneHeight = std::min(height, SceneHeight), sceneWidth = width * sceneHeight / height;
  if (sceneWidth != m_targetWidth || sceneHeight != m_targetHeight)
  {
    if (!m_target)
    {
      glGenFramebuffers(1, &m_target);
      glGenTextures(1, &m_targetTexture);
    }
    glBindTexture(GL_TEXTURE_2D, m_targetTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB10_A2, sceneWidth, sceneHeight, 0, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindFramebuffer(GL_FRAMEBUFFER, m_target);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_targetTexture, 0);
    m_targetWidth = sceneWidth, m_targetHeight = sceneHeight;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, m_target);
  glViewport(0, 0, sceneWidth, sceneHeight);
  glDisable(GL_DEPTH_TEST);
  glDisable(GL_SCISSOR_TEST);
  glDisable(GL_BLEND);
  glClearColor(0, 0, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  const float tanX = (ScreenWidth / 2) / baked::Focal, tanY = tanX * height / width;
  // Column-major: clip = (right / tanX, up / tanY, forward) . direction
  const float view[9] = {frame.right.x / tanX, frame.up.x / tanY, frame.forward.x, frame.right.y / tanX, frame.up.y / tanY,
                         frame.forward.y, frame.right.z / tanX, frame.up.z / tanY, frame.forward.z};
  const auto vec3 = [this](unsigned program, const char* name, const Vec3& v) { glUniform3f(At(program, name), v.x, v.y, v.z); };
  const auto common = [&](unsigned program)
  {
    glUseProgram(program);
    glUniformMatrix3fv(At(program, "uView"), 1, GL_FALSE, view);
    vec3(program, "uHole", frame.hole);
    vec3(program, "uRight", frame.holeRight);
  };
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);

  // 1. The Milky Way glow, bent round the hole. The shadow stays clear black.
  common(m_sky);
  vec3(m_sky, "uE1", frame.holeRight);
  vec3(m_sky, "uE2", frame.holeUp);
  glUniform1f(At(m_sky, "uGain"), baked::SkyMax * frame.fade * (settings.deep ? 1.0f : 0.35f));
  Bind(At(m_sky, "uSky"), 0, GL_TEXTURE_CUBE_MAP, m_cube);
  glBindBuffer(GL_ARRAY_BUFFER, m_meshBuffer);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_meshIndex);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), nullptr);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(4 * sizeof(float)));
  glDrawElements(GL_TRIANGLES, m_meshCount, GL_UNSIGNED_INT, nullptr);
  glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
  glBindTexture(GL_TEXTURE_CUBE_MAP, 0);

  // 2. The disk over the sky.
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  common(m_disk);
  vec3(m_disk, "uUp", frame.holeUp);
  glUniform4f(At(m_disk, "uMap"), baked::Distance, HalfWidth, HalfHeight, 0);
  for (int k = 0; k < 2; ++k)
    glUniform4f(At(m_disk, k ? "uFlow1" : "uFlow0"), frame.flow[k].turns, frame.flow[k].offset, frame.flow[k].weight, frame.flow[k].contrast);
  std::array<float, 16> spots{};
  const int spotCount = std::clamp(frame.spotCount, 0, 4);
  for (int i = 0; i < spotCount; ++i)
  {
    const Spot& spot = frame.spots[i];
    spots[i * 4] = spot.azimuth, spots[i * 4 + 1] = spot.radius, spots[i * 4 + 2] = spot.gain;
    spots[i * 4 + 3] = 1 / (2 * spot.size * spot.size);
  }
  glUniform4fv(At(m_disk, "uSpot"), 4, spots.data());
  glUniform1i(At(m_disk, "uSpots"), spotCount);
  glUniform4f(At(m_disk, "uDisk"), baked::DiskInner, 1 / (baked::DiskOuter - baked::DiskInner), baked::NoiseGain, baked::GlowMax);
  glUniform3fv(At(m_disk, "uTint"), 1, settings.accent.data());
  glUniform3fv(At(m_disk, "uJetTint"), 1, settings.accent2.data());
  const float jetRoot = frame.jet * std::min(frame.jetFront / 12, 1.0f);
  glUniform3f(At(m_disk, "uLevel"), frame.activity, 0.6f * jetRoot, frame.fade);
  Bind(At(m_disk, "uOrder0"), 0, GL_TEXTURE_2D, m_order0);
  Bind(At(m_disk, "uOrder1"), 1, GL_TEXTURE_2D, m_order1);
  Bind(At(m_disk, "uExtra"), 2, GL_TEXTURE_2D, m_extra);
  Bind(At(m_disk, "uNoise"), 3, GL_TEXTURE_2D, m_noise);
  glBindBuffer(GL_ARRAY_BUFFER, m_quadBuffer);
  glDisableVertexAttribArray(1);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  // 3. The jet burst beyond the disk, along the disk axis.
  if (frame.jet > 0.004f)
  {
    glBlendFunc(GL_ONE, GL_ONE);
    common(m_jet);
    vec3(m_jet, "uAxis", frame.holeUp * std::cos(baked::Elevation) - frame.hole * std::sin(baked::Elevation));
    glUniform4f(At(m_jet, "uMap"), baked::Distance, 7, 78, 0);
    glUniform3fv(At(m_jet, "uTint"), 1, settings.accent2.data());
    glUniform2f(At(m_jet, "uBurst"), frame.jet * frame.fade, frame.jetFront);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  }

  // 4. Captured gas: wide soft lights cost the same at every screen size when drawn here.
  glBlendFunc(GL_ONE, GL_ONE);
  common(m_star);
  vec3(m_star, "uUp", frame.holeUp);
  Bind(At(m_star, "uLens"), 0, GL_TEXTURE_2D, m_lens);
  Bind(At(m_star, "uCover"), 1, GL_TEXTURE_2D, m_extra);
  const auto bodies = [&](float softFrom, float softTo, float pixel)
  {
    if (frame.pointCount <= 0) return;
    glUniform4f(At(m_star, "uMap"), baked::Distance, 0.5f / HalfWidth, 0.5f / HalfHeight, pixel);
    glUniform2f(At(m_star, "uSoft"), softFrom, softTo);
    glBindBuffer(GL_ARRAY_BUFFER, m_bodyBuffer);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Point), nullptr);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Point), reinterpret_cast<void*>(offsetof(Point, light)));
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(Point), reinterpret_cast<void*>(offsetof(Point, soft)));
    for (float second : {0.0f, 1.0f})
    {
      glUniform3f(At(m_star, "uPass"), second, frame.fade, baked::Shadow);
      glDrawArrays(GL_POINTS, 0, frame.pointCount);
    }
    glDisableVertexAttribArray(2);
  };
  if (frame.pointCount > 0)
  {
    glBindBuffer(GL_ARRAY_BUFFER, m_bodyBuffer);
    glBufferSubData(GL_ARRAY_BUFFER, 0, frame.pointCount * sizeof(Point), frame.points.data());
  }
  bodies(SoftLimit, 1e6f, sceneHeight / ScreenHeight);

  // 5. Scale to the screen and dither.
  glBindFramebuffer(GL_FRAMEBUFFER, m_screen);
  glViewport(x, y, width, height);
  glDisable(GL_BLEND);
  glUseProgram(m_present);
  Bind(At(m_present, "uScene"), 0, GL_TEXTURE_2D, m_targetTexture);
  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, 0);
  glDisableVertexAttribArray(1);
  glBindBuffer(GL_ARRAY_BUFFER, m_quadBuffer);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

  // Catalogue stars at screen resolution, primary and secondary images, as additive points.
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE);
  glUseProgram(m_star);
  Bind(At(m_star, "uLens"), 0, GL_TEXTURE_2D, m_lens);
  Bind(At(m_star, "uCover"), 1, GL_TEXTURE_2D, m_extra);
  glUniform4f(At(m_star, "uMap"), baked::Distance, 0.5f / HalfWidth, 0.5f / HalfHeight, height / ScreenHeight);
  glUniform2f(At(m_star, "uSoft"), 0, SoftLimit);
  glEnableVertexAttribArray(1);
  glVertexAttrib1f(2, 0);
  glBindBuffer(GL_ARRAY_BUFFER, m_starBuffer);
  glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 7 * sizeof(float), nullptr);
  glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<void*>(4 * sizeof(float)));
  // Primary images: cells inside the view, with room for the bend near the hole. Secondary images
  // are only bright enough close behind the hole. Neighbouring cells share one draw call.
  const float viewReach = std::atan(std::hypot(tanX, tanY)) + 0.18f, holeReach = 0.7f;
  for (float second : {0.0f, 1.0f})
  {
    glUniform3f(At(m_star, "uPass"), second, frame.fade, baked::Shadow);
    const Vec3& axis = second > 0 ? frame.hole : frame.forward;
    const float reach = second > 0 ? holeReach : viewReach;
    int first = 0, count = 0;
    for (const Cell& cell : m_cells)
    {
      const int wanted = settings.deep ? cell.count : cell.bright;
      const bool seen = wanted > 0 && Dot(cell.centre, axis) > std::cos(std::min(reach + cell.radius, 3.14159f));
      if (seen && count && first + count == cell.first)
      {
        count += wanted;
        continue;
      }
      if (count) glDrawArrays(GL_POINTS, first, count);
      first = cell.first, count = seen ? wanted : 0;
      if (seen && wanted < cell.count)
      {
        glDrawArrays(GL_POINTS, first, count);
        count = 0;
      }
    }
    if (count) glDrawArrays(GL_POINTS, first, count);
  }

  // 6. Story bodies with a sharp image: stars round the hole and solid captured matter.
  bodies(0, SoftLimit, height / ScreenHeight);

  // 7. Clock and date.
  if (!clock.hours.empty())
  {
    std::vector<float> digits, colon, date;
    const float left = frame.clockX, top = frame.clockY;
    Text(digits, clock.hours, 0, left + 132, top, 120, 0, 1);
    Text(digits, clock.minutes, 0, left + 160, top, 120, 0, -1);
    Text(colon, ":", 0, left + 146, top, 120, 0, 0);
    if (clock.month >= 1 && clock.month <= 12) Text(date, baked::Months[clock.month - 1], 1, left + 138, top + 116, 40, 7.48f, 1);
    Text(date, clock.day, 1, left + 154, top + 116, 40, 7.48f, -1);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(m_glyph);
    Bind(At(m_glyph, "uAtlas"), 0, GL_TEXTURE_2D, m_atlas);
    glDisableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, m_textBuffer);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);
    const std::pair<const std::vector<float>*, float> runs[] = {{&digits, 0.34f}, {&colon, 0.24f}, {&date, 0.26f}};
    for (const auto& [quads, alpha] : runs)
    {
      glBufferData(GL_ARRAY_BUFFER, quads->size() * sizeof(float), quads->data(), GL_STREAM_DRAW);
      glUniform4f(At(m_glyph, "uColour"), 244 / 255.0f, 247 / 255.0f, 251 / 255.0f, alpha * frame.fade);
      glDrawArrays(GL_TRIANGLES, 0, static_cast<int>(quads->size() / 4));
    }
  }

  glDisableVertexAttribArray(0);
  glDisableVertexAttribArray(1);
  glBindBuffer(GL_ARRAY_BUFFER, 0);
  for (int unit = 3; unit >= 0; --unit)
  {
    glActiveTexture(GL_TEXTURE0 + unit);
    glBindTexture(GL_TEXTURE_2D, 0);
  }
  glUseProgram(0);
  glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_ALPHA, GL_ONE);
}
}
