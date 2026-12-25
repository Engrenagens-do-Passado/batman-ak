"""@brief Build local luma fingerprints from verified 29.97 fps Knight USM video packets only."""

import argparse
import hashlib
import json
from pathlib import Path
import sqlite3
import struct
import subprocess
from contextlib import closing
from concurrent.futures import ThreadPoolExecutor


def packets(stream, digest, decoder):
    """@brief Validate CRI packet bounds, hash subtitle evidence and stream only the MPEG elementary video."""
    frames = 0
    size = stream.seek(0, 2)
    stream.seek(0)
    while stream.tell() < size:
        header = stream.read(32)
        if len(header) != 32 or header[9] != 24:
            raise ValueError("Unexpected CRI header")
        length = int.from_bytes(header[4:8], "big") - 24
        padding = int.from_bytes(header[10:12], "big")
        if length < padding or stream.tell() + length > size:
            raise ValueError("Out-of-bounds CRI payload")
        if header[15] != 0 or header[:4] not in (b"@SFV", b"@SBT"):
            stream.seek(length, 1)
            continue
        data = stream.read(length - padding)
        stream.seek(padding, 1)
        if header[:4] == b"@SBT":
            digest.update(data)
        else:
            if frames == 0 and (data[:4] != b"\x00\x00\x01\xb3" or data[4:8] != b"\x78\x04\x38\x14"):
                raise ValueError("Expected Knight 1920x1080 MPEG video at 30000/1001 fps")
            decoder.write(data)
            frames += 1
    return frames


def fingerprint(source, metadata):
    """@brief Keep only each decoded frame's upper 32 by 11 cells, outside the subtitle panel."""
    if source.stat().st_size != metadata["Length"]:
        raise ValueError("Wrong movie length for " + source.name)
    digest = hashlib.sha256()
    # The input contains one elementary video stream. No audio is decoded or stored.
    command = ["ffmpeg", "-nostdin", "-v", "error", "-xerror", "-f", "mpegvideo", "-i", "pipe:0",
               "-an", "-vf", "scale=32:18:flags=area,format=gray,crop=32:11:0:0",
               "-fps_mode", "passthrough", "-f", "rawvideo", "pipe:1"]
    # Drain the tiny output on a separate thread so long movies cannot fill the pipe.
    with source.open("rb") as stream, subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as decoder:
        with ThreadPoolExecutor(max_workers=1) as pool:
            result = pool.submit(decoder.stdout.read)
            with decoder.stdin:
                count = packets(stream, digest, decoder.stdin)
            pixels = result.result()
        if decoder.wait() or count == 0 or len(pixels) != count * 352:
            raise ValueError("Incomplete MPEG decode for " + source.name)
    if digest.hexdigest() != metadata["subtitleSha256"]:
        raise ValueError("Movie subtitle packets differ from the local C# catalog")
    return pixels


def build(movie_dir, database, output):
    """@brief Bind fingerprints to original event IDs without copying subtitle text or game files."""
    if output.exists() or output.resolve().is_relative_to(movie_dir.resolve().parents[1]):
        raise ValueError("Use a fresh index outside the game")
    records = []
    with closing(sqlite3.connect(database.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        if db.execute("SELECT title_id,build_id FROM game").fetchall() != [("batman-arkham-knight", "steam-13250859")]:
            raise ValueError("Expected Knight Steam 13250859")
        for event, provenance in db.execute("SELECT id,provenance FROM source WHERE id LIKE 'movie:%' ORDER BY id"):
            metadata = json.loads(provenance)
            name = metadata["name"]
            if name not in {"Intro.usm", "Intro_Part_2.usm", "Ending.usm", "CH10_Press_Gathers.usm"} or event != "movie:" + name[:-4]:
                raise ValueError("Unexpected Knight movie identity")
            pixels = fingerprint(movie_dir / name, metadata)
            encoded = event.encode("ascii")
            records.append(struct.pack("<II", len(encoded), len(pixels) // 352) + encoded + pixels)
            print(event, len(pixels) // 352, "samples", flush=True)
    if len(records) != 4:
        raise ValueError("Incomplete Knight catalog")
    with output.open("xb") as stream:
        stream.write(b"HKM2" + b"".join(records))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("movies", type=Path)
    parser.add_argument("database", type=Path)
    parser.add_argument("output", type=Path)
    options = parser.parse_args()
    build(options.movies, options.database, options.output)
