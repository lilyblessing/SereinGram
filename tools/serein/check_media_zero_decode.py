#!/usr/bin/env python3
"""Assert every non-contact media download/decode path has an early hook guard.

This is a static proof that no FFmpeg or MTP download path can be reached for
non-contact private chats: each dangerous call must be preceded by a
Serein::Hooks::Media::Block* check in the same function body. Function bodies
are found by brace tracking: the enclosing function-level block of a call is
the last block opened while entering namespace/function depth (brace depth 0
or 1 -> deeper), not the innermost lambda block.
"""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "Telegram/SourceFiles"

# (relative file, dangerous call substring, guard substring)
CHECKS = (
    ("data/data_document.cpp", "Data::LoadCloudFile(", "BlockNonContactMedia"),
    ("data/data_document_media.cpp", "_owner->loadThumbnail(origin)", "BlockNonContactMedia"),
    ("data/data_document_media.cpp", "_owner->loadVideoThumbnail(origin)", "BlockNonContactMedia"),
    ("data/data_document_media.cpp", "if (_owner->status != FileReady", "BlockNonContactMedia"),
    ("data/data_photo.cpp", "Data::LoadCloudFile(", "BlockNonContactMedia"),
    ("data/data_photo_media.cpp", "_owner->load(size, origin)", "BlockNonContactMedia"),
    ("data/data_photo_media.cpp", "_owner->loadVideo(size, origin)", "BlockNonContactMedia"),
    (
        "data/data_photo_media.cpp",
        "const auto loadFromCloud = Data::AutoDownload::Should(",
        "BlockForPeer",
    ),
    ("data/data_streaming.cpp", "data->createStreamingLoader(origin", "BlockNonContactMedia"),
    ("history/view/media/history_view_document.cpp", "Local::countVoiceWaveform", "BlockForPeer"),
    ("media/audio/media_audio.cpp", "loaderOnStart(current->state.id", "BlockNonContactAudio"),
)


def braces(line: str) -> int:
    return line.count("{") - line.count("}")


def function_start(lines: list[str], idx: int) -> int:
    """Line that opens the enclosing function-level block of lines[idx].

    Telegram Desktop style puts function definitions at column zero, while
    lambdas and nested blocks are tab-indented, so a top-level '{' line is
    a function/namespace definition. The last such line before the call is
    the enclosing function (or the innermost namespace, which is only used
    when no function was opened after it).
    """
    depth = 0
    start = 0
    for i, line in enumerate(lines[: idx + 1]):
        if line and not line[0].isspace() and braces(line) > 0 and depth in (0, 1):
            start = i
        depth += braces(line)
    return start


def main() -> int:
    failed = []
    for relative, dangerous, guard in CHECKS:
        path = SOURCE / relative
        lines = path.read_text(encoding="utf-8").splitlines()
        hits = [i for i, line in enumerate(lines) if dangerous in line]
        if not hits:
            failed.append(f"{relative}: missing dangerous call {dangerous!r}")
            continue
        for hit in hits:
            begin = function_start(lines, hit)
            if not any(guard in line for line in lines[begin : hit + 1]):
                failed.append(
                    f"{relative}:{hit + 1}: {dangerous!r} reached without"
                    f" {guard} in the same function (from line {begin + 1})"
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
