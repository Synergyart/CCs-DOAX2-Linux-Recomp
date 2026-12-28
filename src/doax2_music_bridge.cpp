#include "generated/default/doax2_pch.h"
#include "doax2_music_bridge.h"

#include <cstdint>

#include <rex/audio/title_playlist_player.h>
#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(doax2_music_volume_bridge, false, "DOAX2",
                    "Apply DOAX2's Music Volume setting to host title music")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace {

constexpr uint32_t kMusicVolumeFloatAddress = 0x8397D290;
constexpr uint32_t kMusicVolumeMirrorAddress = 0x8397D294;
constexpr uint32_t kMusicVolumeIntegerAddress = 0x8398A5D8;

doax2::MusicVolumeBridge music_bridge;

}

void Doax2ProbeMusicSetting(uint8_t* base) {
  if (!REXCVAR_GET(doax2_music_volume_bridge)) return;
  if (!rex::audio::GetTitlePlaylistDiagnostics().playing) return;

  const auto update = music_bridge.Sample(
      REX_LOAD_U32(kMusicVolumeFloatAddress),
      REX_LOAD_U32(kMusicVolumeMirrorAddress),
      REX_LOAD_U8(kMusicVolumeIntegerAddress));
  if (!update) return;

  rex::audio::SetTitlePlaylistVolume(update->unit);
  if (update->initial_latch) {
    REXLOG_INFO("DOAX2 Music Volume direct bridge initialized: address {:08X}, mirror {:08X}, integer {:08X}; title {} -> requested {:.3f}, effective_gain {:.3f}",
                kMusicVolumeFloatAddress, kMusicVolumeMirrorAddress,
                kMusicVolumeIntegerAddress, update->percent, update->unit,
                update->unit * 0.25f);
  } else {
    REXLOG_INFO("DOAX2 Music Volume bridge: title {} -> requested {:.3f}, effective_gain {:.3f}",
                update->percent, update->unit, update->unit * 0.25f);
  }
}
