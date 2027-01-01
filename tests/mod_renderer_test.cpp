#include <rex/graphics/mod_renderer_registry.h>
#include <rex/graphics/pipeline/texture/util.h>

#include "../sdk/rexglue-sdk/src/graphics/vulkan/mod_texture_io.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

void Check(bool condition, const char* message) {
  if (!condition) {
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::exit(1);
  }
}

void WriteLe32(uint8_t* p, uint32_t v) {
  p[0] = uint8_t(v & 0xFFu);
  p[1] = uint8_t((v >> 8) & 0xFFu);
  p[2] = uint8_t((v >> 16) & 0xFFu);
  p[3] = uint8_t((v >> 24) & 0xFFu);
}

uint32_t MakeFourCc(char a, char b, char c, char d) {
  return uint32_t(uint8_t(a)) | (uint32_t(uint8_t(b)) << 8) | (uint32_t(uint8_t(c)) << 16) |
         (uint32_t(uint8_t(d)) << 24);
}

std::vector<uint8_t> BuildDx10Dds(uint32_t width, uint32_t height, uint32_t mip_count,
                                  uint32_t array_size, uint32_t dxgi_format, bool is_cube,
                                  uint32_t block_w, uint32_t block_h, uint32_t bpb,
                                  uint8_t fill_byte) {
  std::vector<uint8_t> buf(148, 0);
  WriteLe32(buf.data() + 0, 0x20534444u);
  WriteLe32(buf.data() + 4, 124u);
  WriteLe32(buf.data() + 8, 0x1007u | (mip_count > 1 ? 0x20000u : 0u));
  WriteLe32(buf.data() + 12, height);
  WriteLe32(buf.data() + 16, width);
  WriteLe32(buf.data() + 28, mip_count);
  WriteLe32(buf.data() + 76, 32u);
  WriteLe32(buf.data() + 80, 0x4u);
  WriteLe32(buf.data() + 84, MakeFourCc('D', 'X', '1', '0'));
  WriteLe32(buf.data() + 108, 0x1000u);
  if (is_cube) {
    WriteLe32(buf.data() + 112, 0x200u | 0xFC00u);
  }
  WriteLe32(buf.data() + 128, dxgi_format);
  WriteLe32(buf.data() + 132, 3u);
  WriteLe32(buf.data() + 136, is_cube ? 0x4u : 0u);
  WriteLe32(buf.data() + 140, is_cube ? 1u : array_size);

  const uint32_t total_layers = is_cube ? 6u : array_size;
  for (uint32_t layer = 0; layer < total_layers; ++layer) {
    uint32_t mw = width;
    uint32_t mh = height;
    for (uint32_t m = 0; m < mip_count; ++m) {
      uint32_t bw = (mw + block_w - 1) / block_w;
      uint32_t bh = (mh + block_h - 1) / block_h;
      size_t sz = size_t(bw) * bh * bpb;
      buf.insert(buf.end(), sz, uint8_t(fill_byte + m + layer));
      mw = std::max(1u, mw >> 1);
      mh = std::max(1u, mh >> 1);
    }
  }
  return buf;
}

std::vector<uint8_t> BuildLegacyFourCcDds(uint32_t width, uint32_t height, uint32_t fourcc,
                                          uint32_t bpb) {
  std::vector<uint8_t> buf(128, 0);
  WriteLe32(buf.data() + 0, 0x20534444u);
  WriteLe32(buf.data() + 4, 124u);
  WriteLe32(buf.data() + 8, 0x1007u);
  WriteLe32(buf.data() + 12, height);
  WriteLe32(buf.data() + 16, width);
  WriteLe32(buf.data() + 28, 1u);
  WriteLe32(buf.data() + 76, 32u);
  WriteLe32(buf.data() + 80, 0x4u);
  WriteLe32(buf.data() + 84, fourcc);
  WriteLe32(buf.data() + 108, 0x1000u);
  uint32_t bw = (width + 3) / 4;
  uint32_t bh = (height + 3) / 4;
  buf.insert(buf.end(), size_t(bw) * bh * bpb, 0x5Au);
  return buf;
}

void TestDdsParsing() {
  using namespace rex::graphics::vulkan;
  ModDecodedTexture tex;

  auto bc7 = BuildDx10Dds(8, 8, 4, 1, 98u, false, 4, 4, 16, 0x10);
  Check(ParseDdsMemory(bc7.data(), bc7.size(), kModMaxTextureDimension, tex),
        "BC7 8x8 4-mip DX10 DDS should parse");
  Check(tex.format_unsigned == VK_FORMAT_BC7_UNORM_BLOCK, "BC7 format mismatch");
  Check(tex.width == 8 && tex.height == 8, "BC7 dimensions mismatch");
  Check(tex.mip_levels == 4 && tex.array_layers == 1 && !tex.is_cube, "BC7 mip/layer mismatch");
  Check(tex.subresources.size() == 4, "BC7 subresource count mismatch");
  Check(tex.subresources[0].byte_size == 64 && tex.subresources[1].byte_size == 16 &&
            tex.subresources[2].byte_size == 16 && tex.subresources[3].byte_size == 16,
        "BC7 mip byte sizes mismatch");

  auto dxt1 = BuildLegacyFourCcDds(16, 8, MakeFourCc('D', 'X', 'T', '1'), 8);
  Check(ParseDdsMemory(dxt1.data(), dxt1.size(), kModMaxTextureDimension, tex),
        "DXT1 legacy DDS should parse");
  Check(tex.format_unsigned == VK_FORMAT_BC1_RGBA_UNORM_BLOCK, "DXT1 format mismatch");
  Check(tex.width == 16 && tex.height == 8 && tex.mip_levels == 1, "DXT1 dims mismatch");

  auto dxt5 = BuildLegacyFourCcDds(16, 16, MakeFourCc('D', 'X', 'T', '5'), 16);
  Check(ParseDdsMemory(dxt5.data(), dxt5.size(), kModMaxTextureDimension, tex),
        "DXT5 legacy DDS should parse");
  Check(tex.format_unsigned == VK_FORMAT_BC3_UNORM_BLOCK, "DXT5 format mismatch");

  auto ati2 = BuildLegacyFourCcDds(8, 8, MakeFourCc('A', 'T', 'I', '2'), 16);
  Check(ParseDdsMemory(ati2.data(), ati2.size(), kModMaxTextureDimension, tex),
        "ATI2 legacy DDS should parse");
  Check(tex.format_unsigned == VK_FORMAT_BC5_UNORM_BLOCK &&
            tex.format_signed == VK_FORMAT_BC5_SNORM_BLOCK,
        "ATI2 format mismatch");

  auto rgba16f = BuildDx10Dds(4, 4, 1, 1, 10u, false, 1, 1, 8, 0x20);
  Check(ParseDdsMemory(rgba16f.data(), rgba16f.size(), kModMaxTextureDimension, tex),
        "RGBA16F DX10 DDS should parse");
  Check(tex.format_unsigned == VK_FORMAT_R16G16B16A16_SFLOAT, "RGBA16F format mismatch");

  auto cube = BuildDx10Dds(4, 4, 2, 1, 28u, true, 1, 1, 4, 0x30);
  Check(ParseDdsMemory(cube.data(), cube.size(), kModMaxTextureDimension, tex),
        "RGBA8 cubemap DDS should parse");
  Check(tex.is_cube && tex.array_layers == 6 && tex.mip_levels == 2 &&
            tex.subresources.size() == 12,
        "Cubemap layers/mips mismatch");

  auto oversized = BuildDx10Dds(8196, 4, 1, 1, 98u, false, 4, 4, 16, 0);
  Check(!ParseDdsMemory(oversized.data(), oversized.size(), kModMaxTextureDimension, tex),
        "DDS exceeding 8192 width must be rejected");

  auto oversized_h = BuildDx10Dds(4, 16384, 1, 1, 98u, false, 4, 4, 16, 0);
  Check(!ParseDdsMemory(oversized_h.data(), oversized_h.size(), kModMaxTextureDimension, tex),
        "DDS exceeding 8192 height must be rejected");

  std::vector<uint8_t> truncated(bc7.begin(), bc7.begin() + 160);
  Check(!ParseDdsMemory(truncated.data(), truncated.size(), kModMaxTextureDimension, tex),
        "Truncated DDS payload must be rejected");

  auto bad_magic = dxt1;
  bad_magic[0] = 'X';
  Check(!ParseDdsMemory(bad_magic.data(), bad_magic.size(), kModMaxTextureDimension, tex),
        "Invalid DDS magic must be rejected");
}

void TestRgba8MipGeneration() {
  using namespace rex::graphics::vulkan;
  std::vector<uint8_t> rgba(4 * 4 * 4, 0);
  for (uint32_t y = 0; y < 4; ++y) {
    for (uint32_t x = 0; x < 4; ++x) {
      uint8_t* p = rgba.data() + (y * 4 + x) * 4;
      p[0] = uint8_t(x < 2 ? 100 : 200);
      p[1] = uint8_t(y < 2 ? 40 : 120);
      p[2] = 80;
      p[3] = 255;
    }
  }
  ModDecodedTexture tex;
  Check(BuildRgba8WithMipmaps(rgba.data(), 4, 4, kModMaxTextureDimension, tex),
        "BuildRgba8WithMipmaps 4x4 should succeed");
  Check(tex.format_unsigned == VK_FORMAT_R8G8B8A8_UNORM, "RGBA8 format mismatch");
  Check(tex.mip_levels == 3 && tex.subresources.size() == 3, "4x4 mip count should be 3");
  Check(tex.subresources[0].width == 4 && tex.subresources[0].height == 4, "mip 0 dims");
  Check(tex.subresources[1].width == 2 && tex.subresources[1].height == 2, "mip 1 dims");
  Check(tex.subresources[2].width == 1 && tex.subresources[2].height == 1, "mip 2 dims");

  const uint8_t* mip2 = tex.data.data() + tex.subresources[2].byte_offset;
  Check(mip2[0] == 150 && mip2[1] == 80 && mip2[2] == 80 && mip2[3] == 255,
        "Mip 2 box-filter average mismatch");

  Check(!BuildRgba8WithMipmaps(rgba.data(), 8193, 4, kModMaxTextureDimension, tex),
        "RGBA8 exceeding max_dim must be rejected");
  Check(!BuildRgba8WithMipmaps(nullptr, 4, 4, kModMaxTextureDimension, tex),
        "Null RGBA8 pointer must be rejected");
}

void TestTileSlackHashInvariance() {
  using namespace rex::graphics;
  using namespace rex::graphics::vulkan;

  {
    const uint32_t w = 40;
    const uint32_t h = 40;
    const uint32_t blocks_x = (w + 3) / 4;
    const uint32_t blocks_y = (h + 3) / 4;
    const uint32_t pitch_blocks = 32;
    const uint32_t bpb = 8;
    const uint32_t extent = 32 * 32 * bpb;
    std::vector<uint8_t> buf(extent, 0xAA);
    std::vector<uint8_t> active_mask(extent, 0);

    for (uint32_t by = 0; by < blocks_y; ++by) {
      for (uint32_t bx = 0; bx < blocks_x; ++bx) {
        uint32_t off = uint32_t(texture_util::GetTiledOffset2D(int32_t(bx), int32_t(by),
                                                               pitch_blocks, 3));
        Check(off + bpb <= extent, "DXT1 tiled offset in bounds");
        for (uint32_t k = 0; k < bpb; ++k) {
          buf[off + k] = uint8_t((bx * 17 + by * 31 + k) & 0xFFu);
          active_mask[off + k] = 1;
        }
      }
    }

    GuestTextureHashDesc desc;
    desc.width = w;
    desc.height = h;
    desc.depth_or_layers = 1;
    desc.format = xenos::TextureFormat::k_DXT1;
    desc.dimension = xenos::DataDimension::k2DOrStacked;
    desc.tiled = true;
    desc.row_pitch_bytes = pitch_blocks * bpb;
    desc.level_data_extent_bytes = extent;

    uint64_t h1 = ComputeGuestTextureContentHashFromBytes(buf.data(), desc);
    Check(h1 != 0, "DXT1 tiled content hash should be non-zero");

    uint32_t slack_mutated = 0;
    for (uint32_t i = 0; i < extent; ++i) {
      if (!active_mask[i]) {
        buf[i] = uint8_t((i * 73 + 19) & 0xFFu);
        ++slack_mutated;
      }
    }
    Check(slack_mutated > 0, "DXT1 test buffer must have non-zero tile padding slack");
    uint64_t h2 = ComputeGuestTextureContentHashFromBytes(buf.data(), desc);
    Check(h1 == h2, "DXT1 tiled hash must be invariant to tile padding slack");

    uint32_t sample_off = uint32_t(texture_util::GetTiledOffset2D(3, 4, pitch_blocks, 3));
    buf[sample_off] ^= 0x01u;
    uint64_t h3 = ComputeGuestTextureContentHashFromBytes(buf.data(), desc);
    Check(h3 != h1, "DXT1 tiled hash must change when an active texel block changes");
  }

  {
    const uint32_t w = 20;
    const uint32_t h = 20;
    const uint32_t pitch_blocks = 32;
    const uint32_t bpb = 1;
    const uint32_t extent = 4096;
    std::vector<uint8_t> buf(extent, 0xCC);
    std::vector<uint8_t> active_mask(extent, 0);

    for (uint32_t y = 0; y < h; ++y) {
      for (uint32_t x = 0; x < w; ++x) {
        uint32_t off = uint32_t(texture_util::GetTiledOffset2D(int32_t(x), int32_t(y),
                                                               pitch_blocks, 0));
        Check(off < extent, "k_8 tiled offset in bounds");
        buf[off] = uint8_t((x * 13 + y * 29 + 7) & 0xFFu);
        active_mask[off] = 1;
      }
    }

    GuestTextureHashDesc desc;
    desc.width = w;
    desc.height = h;
    desc.depth_or_layers = 1;
    desc.format = xenos::TextureFormat::k_8;
    desc.dimension = xenos::DataDimension::k2DOrStacked;
    desc.tiled = true;
    desc.row_pitch_bytes = pitch_blocks * bpb;
    desc.level_data_extent_bytes = extent;

    uint64_t h1 = ComputeGuestTextureContentHashFromBytes(buf.data(), desc);
    Check(h1 != 0, "k_8 tiled hash should be non-zero");

    for (uint32_t i = 0; i < extent; ++i) {
      if (!active_mask[i]) {
        buf[i] = uint8_t((i * 53 + 11) & 0xFFu);
      }
    }
    uint64_t h2 = ComputeGuestTextureContentHashFromBytes(buf.data(), desc);
    Check(h1 == h2, "k_8 tiled hash (bpb < 4) must be invariant to tile slack");

    uint32_t sample_off = uint32_t(texture_util::GetTiledOffset2D(5, 6, pitch_blocks, 0));
    buf[sample_off] ^= 0x80u;
    uint64_t h3 = ComputeGuestTextureContentHashFromBytes(buf.data(), desc);
    Check(h3 != h1, "k_8 tiled hash must change when an active texel changes");
  }

  {
    const uint32_t w = 18;
    const uint32_t h = 18;
    const uint32_t pitch_blocks = 32;
    const uint32_t bpb = 2;
    const uint32_t extent = 4096;
    std::vector<uint8_t> buf(extent, 0xEE);
    std::vector<uint8_t> active_mask(extent, 0);

    for (uint32_t y = 0; y < h; ++y) {
      for (uint32_t x = 0; x < w; ++x) {
        uint32_t off = uint32_t(texture_util::GetTiledOffset2D(int32_t(x), int32_t(y),
                                                               pitch_blocks, 1));
        Check(off + 2 <= extent, "k_8_8 tiled offset in bounds");
        buf[off] = uint8_t(x + 1);
        buf[off + 1] = uint8_t(y + 2);
        active_mask[off] = 1;
        active_mask[off + 1] = 1;
      }
    }

    GuestTextureHashDesc desc;
    desc.width = w;
    desc.height = h;
    desc.depth_or_layers = 1;
    desc.format = xenos::TextureFormat::k_8_8;
    desc.dimension = xenos::DataDimension::k2DOrStacked;
    desc.tiled = true;
    desc.row_pitch_bytes = pitch_blocks * bpb;
    desc.level_data_extent_bytes = extent;

    uint64_t h1 = ComputeGuestTextureContentHashFromBytes(buf.data(), desc);
    for (uint32_t i = 0; i < extent; ++i) {
      if (!active_mask[i]) {
        buf[i] ^= 0xFFu;
      }
    }
    uint64_t h2 = ComputeGuestTextureContentHashFromBytes(buf.data(), desc);
    Check(h1 == h2, "k_8_8 tiled hash (bpb == 2) must be invariant to tile slack");
  }
}

void TestDumpWriters() {
  using namespace rex::graphics;
  using namespace rex::graphics::vulkan;

  std::filesystem::path tmp_dir =
      std::filesystem::temp_directory_path() / "doax2_mod_renderer_test_dump";
  std::error_code ec;
  std::filesystem::remove_all(tmp_dir, ec);
  std::filesystem::create_directories(tmp_dir, ec);

  GuestTextureDumpJob dxt1_png_job;
  dxt1_png_job.content_hash = 0x1122334455667788ull;
  dxt1_png_job.width = 4;
  dxt1_png_job.height = 4;
  dxt1_png_job.format = xenos::TextureFormat::k_DXT1;
  dxt1_png_job.endianness = xenos::Endian::kNone;
  dxt1_png_job.dump_format = ModDumpFormat::kPngAutoDds;
  dxt1_png_job.dump_dir = tmp_dir;
  dxt1_png_job.untiled_base_bytes = {0x00, 0xF8, 0x1F, 0x00, 0x00, 0x55, 0xAA, 0xFF};
  Check(ExecuteGuestTextureDumpJob(dxt1_png_job), "DXT1 PNG dump job should succeed");
  const auto png_path = tmp_dir / "1122334455667788_4x4_k_DXT1.png";
  Check(std::filesystem::exists(png_path), "DXT1 kPngAutoDds should produce .png file");
  {
    std::ifstream in(png_path, std::ios::binary);
    uint8_t sig[8] = {};
    in.read(reinterpret_cast<char*>(sig), 8);
    const uint8_t expected[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    Check(std::memcmp(sig, expected, 8) == 0, "Dumped PNG signature mismatch");
  }

  GuestTextureDumpJob bc5_auto_job;
  bc5_auto_job.content_hash = 0xAABBCCDDEEFF0011ull;
  bc5_auto_job.width = 4;
  bc5_auto_job.height = 4;
  bc5_auto_job.format = xenos::TextureFormat::k_DXN;
  bc5_auto_job.endianness = xenos::Endian::kNone;
  bc5_auto_job.dump_format = ModDumpFormat::kPngAutoDds;
  bc5_auto_job.dump_dir = tmp_dir;
  bc5_auto_job.untiled_base_bytes.assign(16, 0x7F);
  Check(ExecuteGuestTextureDumpJob(bc5_auto_job), "BC5 auto-DDS dump job should succeed");
  const auto bc5_dds_path = tmp_dir / "AABBCCDDEEFF0011_4x4_k_DXN.dds";
  Check(std::filesystem::exists(bc5_dds_path), "BC5 kPngAutoDds should fall back to .dds");
  {
    ModDecodedTexture roundtrip;
    Check(LoadModTextureFile(bc5_dds_path, kModMaxTextureDimension, roundtrip),
          "Dumped BC5 DDS should round-trip through LoadModTextureFile");
    Check(roundtrip.format_unsigned == VK_FORMAT_BC5_UNORM_BLOCK && roundtrip.width == 4 &&
              roundtrip.height == 4,
          "Dumped BC5 DDS roundtrip metadata mismatch");
  }

  GuestTextureDumpJob raw_dds_job = dxt1_png_job;
  raw_dds_job.content_hash = 0x0102030405060708ull;
  raw_dds_job.dump_format = ModDumpFormat::kRawDds;
  Check(ExecuteGuestTextureDumpJob(raw_dds_job), "DXT1 raw DDS dump job should succeed");
  const auto raw_dds_path = tmp_dir / "0102030405060708_4x4_k_DXT1.dds";
  Check(std::filesystem::exists(raw_dds_path), "kRawDds should produce .dds file");
  {
    ModDecodedTexture roundtrip;
    Check(LoadModTextureFile(raw_dds_path, kModMaxTextureDimension, roundtrip),
          "Dumped raw DXT1 DDS should round-trip through LoadModTextureFile");
    Check(roundtrip.format_unsigned == VK_FORMAT_BC1_RGBA_UNORM_BLOCK,
          "Dumped raw DXT1 DDS format mismatch");
  }

  std::filesystem::remove_all(tmp_dir, ec);
}

void TestModRendererRegistry() {
  using namespace rex::graphics;
  auto& reg = ModRendererRegistry::Instance();
  reg.Clear();

  Check(reg.PostFxApplyToPhotos() == true, "PostFxApplyToPhotos default must be true");
  Check(reg.OverrideVramBudgetBytes() == 1024ull * 1024ull * 1024ull,
        "OverrideVramBudgetBytes default must be 1024 MiB");
  Check(reg.DumpFormat() == ModDumpFormat::kPngAutoDds, "DumpFormat default must be kPngAutoDds");

  reg.SetEnabled(true);
  Check(reg.IsEnabled(), "SetEnabled(true)");

  reg.SetDumpConfig(true, "textures-dump", ModDumpFormat::kRawDds);
  Check(reg.DumpTexturesEnabled() && reg.DumpDir() == "textures-dump" &&
            reg.DumpFormat() == ModDumpFormat::kRawDds,
        "SetDumpConfig with kRawDds");
  reg.SetDumpFormat(ModDumpFormat::kPngAutoDds);
  Check(reg.DumpFormat() == ModDumpFormat::kPngAutoDds, "SetDumpFormat");

  reg.RegisterTextureOverride(0xDEADBEEFCAFEBABEull, "mods/a/textures/deadbeefcafebabe.dds");
  auto tex_ov = reg.FindTextureOverride(0xDEADBEEFCAFEBABEull);
  Check(tex_ov.has_value() && *tex_ov == "mods/a/textures/deadbeefcafebabe.dds",
        "RegisterTextureOverride lookup");
  Check(!reg.FindTextureOverride(0x1234ull).has_value(), "Missing texture override");

  ModPostFxPassDesc p0;
  p0.id = "tone";
  p0.glsl_path = "mods/a/shaders/postfx/01_tone.glsl";
  p0.enabled = true;
  p0.params[0] = 1.25f;
  reg.SetPostFxPasses({p0});
  float new_params[16] = {};
  new_params[0] = 2.5f;
  reg.UpdatePostFxPassParams("tone", false, new_params);
  auto passes = reg.GetPostFxPasses();
  Check(passes.size() == 1 && !passes[0].enabled && std::fabs(passes[0].params[0] - 2.5f) < 1e-5f,
        "UpdatePostFxPassParams");

  std::vector<ModMaterialRule> rules;
  ModMaterialRule r_set;
  r_set.shader_hash = 0xAA01ull;
  r_set.is_pixel = true;
  r_set.reg_index = 12;
  r_set.write_mask = 0x5;
  r_set.op = ModConstantOp::kSet;
  r_set.value[0] = 3.0f;
  r_set.value[1] = 99.0f;
  r_set.value[2] = 7.0f;
  r_set.value[3] = 88.0f;
  rules.push_back(r_set);

  ModMaterialRule r_mul;
  r_mul.shader_hash = 0xAA01ull;
  r_mul.is_pixel = true;
  r_mul.reg_index = 12;
  r_mul.write_mask = 0x3;
  r_mul.op = ModConstantOp::kMul;
  r_mul.value[0] = 2.0f;
  r_mul.value[1] = 4.0f;
  rules.push_back(r_mul);

  ModMaterialRule r_add;
  r_add.shader_hash = 0xAA01ull;
  r_add.is_pixel = true;
  r_add.reg_index = 12;
  r_add.write_mask = 0x8;
  r_add.op = ModConstantOp::kAdd;
  r_add.value[3] = 0.5f;
  rules.push_back(r_add);

  ModMaterialRule r_vs;
  r_vs.shader_hash = 0xBB02ull;
  r_vs.is_pixel = false;
  r_vs.reg_index = 4;
  r_vs.write_mask = 0xF;
  r_vs.op = ModConstantOp::kSet;
  r_vs.value[0] = 1.0f;
  r_vs.value[1] = 2.0f;
  r_vs.value[2] = 3.0f;
  r_vs.value[3] = 4.0f;
  rules.push_back(r_vs);

  reg.SetMaterialRules(rules);
  Check(reg.HasMaterialOverrides(), "HasMaterialOverrides");
  Check(reg.HasShaderMaterialOverride(0xAA01ull, true), "HasShaderMaterialOverride PS hit");
  Check(!reg.HasShaderMaterialOverride(0xAA01ull, false), "HasShaderMaterialOverride VS miss");
  Check(reg.HasShaderMaterialOverride(0xBB02ull, false), "HasShaderMaterialOverride VS hit");

  float ps_vec[4] = {10.0f, 5.0f, 20.0f, 1.5f};
  reg.ApplyMaterialConstant(0xAA01ull, true, 12, ps_vec);
  Check(std::fabs(ps_vec[0] - 6.0f) < 1e-5f && std::fabs(ps_vec[1] - 20.0f) < 1e-5f &&
            std::fabs(ps_vec[2] - 7.0f) < 1e-5f && std::fabs(ps_vec[3] - 2.0f) < 1e-5f,
        "ApplyMaterialConstant kSet/kMul/kAdd + write_mask");

  float vs_vec[4] = {};
  reg.ApplyMaterialConstant(0xBB02ull, false, 4, vs_vec);
  Check(std::fabs(vs_vec[0] - 1.0f) < 1e-5f && std::fabs(vs_vec[3] - 4.0f) < 1e-5f,
        "ApplyMaterialConstant VS rule");

  reg.RegisterGuestSpirvOverride(0x7777ull, ModRendererRegistry::kAnyShaderModification,
                                 "mods/a/shaders/guest/7777_any.spv");
  reg.RegisterGuestSpirvOverride(0x7777ull, 0x42ull, "mods/a/shaders/guest/7777_42.spv");
  auto spv_exact = reg.FindGuestSpirvOverride(0x7777ull, 0x42ull);
  auto spv_wild = reg.FindGuestSpirvOverride(0x7777ull, 0x99ull);
  Check(spv_exact.has_value() && *spv_exact == "mods/a/shaders/guest/7777_42.spv",
        "Guest SPIR-V exact match should take precedence over wildcard");
  Check(spv_wild.has_value() && *spv_wild == "mods/a/shaders/guest/7777_any.spv",
        "Guest SPIR-V wildcard fallback");

  uint64_t s0 = reg.ReloadSerial();
  reg.RequestHotReload();
  uint64_t s1 = reg.ReloadSerial();
  uint64_t s2 = reg.IncrementReloadSerial();
  Check(s1 == s0 + 1 && s2 == s1 + 1 && reg.ReloadSerial() == s2,
        "ReloadSerial monotonic increment");

  reg.RequestSingleTextureDump(0x5555ull);
  Check(reg.ConsumeSingleTextureDump(0x5555ull), "Single dump first consume");
  Check(!reg.ConsumeSingleTextureDump(0x5555ull), "Single dump second consume should be false");

  ModInspectorTextureEntry seen_tex;
  seen_tex.content_hash = 0x12345678ull;
  seen_tex.width = 512;
  seen_tex.height = 512;
  seen_tex.overridden = false;
  reg.RecordSeenTexture(seen_tex);
  seen_tex.overridden = true;
  seen_tex.host_width = 2048;
  seen_tex.host_height = 2048;
  reg.RecordSeenTexture(seen_tex);
  auto seen_list = reg.GetSeenTextures();
  Check(seen_list.size() == 1 && seen_list[0].overridden && seen_list[0].host_width == 2048,
        "RecordSeenTexture deduplicates and updates");

  reg.RecordSeenShader(0xA1ull, false);
  reg.RecordSeenShader(0xA1ull, false);
  reg.RecordSeenShader(0xB2ull, true);
  Check(reg.GetSeenShaders(false).size() == 1 && reg.GetSeenShaders(true).size() == 1,
        "RecordSeenShader deduplicates VS/PS separately");

  reg.Clear();
  Check(!reg.IsEnabled() && !reg.HasMaterialOverrides() && reg.GetPostFxPasses().empty(),
        "Clear resets registry state");
}

}

int main() {
  TestDdsParsing();
  TestRgba8MipGeneration();
  TestTileSlackHashInvariance();
  TestDumpWriters();
  TestModRendererRegistry();
  std::printf("PASS: mod_renderer_test\n");
  return 0;
}
