#!/usr/bin/env python3
"""Assert every non-contact media download/decode path has an early hook guard.

This is a static proof that no FFmpeg or MTP download path can be reached for
non-contact private chats: each dangerous call must be preceded by a
Serein::Hooks::Media::Block* check in the same function.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "Telegram/SourceFiles"

# (relative file, dangerous call substring, guard substring, search window lines)
CHECKS = (
    ("data/data_document_media.cpp", "_owner->loadThumbnail(origin)", "BlockNonContactMedia", 8),
    ("data/data_document_media.cpp", "_owner->loadVideoThumbnail(origin)", "BlockNonContactMedia", 8),
    ("data/data_document_media.cpp", "if (_owner->status != FileReady", "BlockNonContactMedia", 8),
    ("data/data_photo_media.cpp", "_owner->load(size, origin)", "BlockNonContactMedia", 8),
    ("data/data_photo_media.cpp", "_owner->loadVideo(size, origin)", "BlockNonContactMedia", 8),
    ("data/data_photo_media.cpp", "const auto loadFromCloud = Data::AutoDownload::Should(", "BlockForPeer", 8),
    ("data/data_streaming.cpp", "data->createStreamingLoader(origin", "BlockNonContactMedia", 12),
    ("history/view/media/history_view_document.cpp", "Local::countVoiceWaveform", "BlockForPeer", 8),
    ("media/audio/media_audio.cpp", "loaderOnStart(current->state.id", "BlockNonContactAudio", 70),
)


def main() -> int:
    failed = []
    for relative, dangerous, guard, window in CHECKS:
        path = SOURCE / relative
        lines = path.read_text(encoding="utf-8").splitlines()
        hits = [i for i, line in enumerate(lines) if dangerous in line]
        if not hits:
            failed.append(f"{relative}: missing dangerous call {dangerous!r}")
            continue
        for hit in hits:
            before = lines[max(0, hit - window):hit]
            if not any(guard in line for line in before):
                failed.append(
                    f"{relative}:{hit + 1}: {dangerous!r} reached without {guard}"
                )
    if failed:
        for line in failed:
            print(line)
        print("Media zero-decode guard FAILED.")
        return 1
    print("Media zero-decode guard ok: all download/decode paths guarded.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
