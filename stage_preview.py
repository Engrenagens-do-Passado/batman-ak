"""@brief Resolve portable preferences into an isolated Knight preview bundle."""

import argparse
from contextlib import closing
import hashlib
import json
from pathlib import Path
import shutil
import sqlite3
import subprocess

## @brief Limit preview staging to the verified 64-bit Steam executable.
DIGEST = "2684b84dec2c31e5a00bff070b00ae41d4fed4fc4bade51e0d5bc64bfe1b83db"
## @brief Use this checkout's registry and adapter even when launched from a game directory.
MODULE = Path(__file__).resolve().parents[2] / "tools" / "GameAccessibility"
## @brief Named JSON settings in the order accepted by the native preview executable.
OPTIONS = ["knight.captionLanguage", "knight.size", "knight.background", "knight.names", "knight.colors"]


def resolve(profile: Path) -> dict:
    """@brief Ask the generic resolver for the exact preview context and reject partial presets."""
    result = subprocess.run(["node", MODULE / "dist/cli.js", "resolve",
                             MODULE / "examples/games/knight-preview.json", profile,
                             "--context", MODULE / "examples/contexts/knight-preview.json"],
                            stdout=subprocess.PIPE, encoding="utf-8")
    if result.returncode not in [0, 2]:
        result.check_returncode()
    plan = json.loads(result.stdout)
    unmet = [key for key, item in plan["results"].items() if item["outcome"] != "met"]
    if result.returncode or not plan["ready"] or unmet:
        raise ValueError("The Knight preview requires exact matches for " + ", ".join(unmet))
    expected = set(OPTIONS)
    if plan["settings"].get("knight.names") == 0:
        expected.remove("knight.colors")
    if set(plan["settings"]) != expected:
        raise ValueError("Set the language, size, opacity, names and any visible speaker colors")
    return plan


def validate_catalog(database: Path, locale: str) -> None:
    """@brief Match the reference event. Its legacy voice label is never displayed as a character."""
    with closing(sqlite3.connect(database.resolve(strict=True).as_uri() + "?mode=ro", uri=True)) as db:
        db.execute("PRAGMA trusted_schema=OFF")
        if db.execute("SELECT title_id,build_id FROM game").fetchall() != [("batman-arkham-knight", "steam-13250859")]:
            raise ValueError("Expected a Knight catalog for Steam 13250859")
        names = db.execute("SELECT name FROM localized_cue WHERE locale=? AND event_id=? "
                           "AND start_ms=0 AND end_ms IS NULL", [locale, "dialogue:Ace.upk#2498"]).fetchall()
        if len(names) != 1 or names[0][0] not in (None, "Batman"):
            raise ValueError("Missing or ambiguous Knight sample")


def write(path: Path, document: dict) -> None:
    """@brief Never replace a prior plan or a user's settings."""
    with path.open("x", encoding="utf-8") as stream:
        json.dump(document, stream, indent=2, ensure_ascii=False)
        stream.write("\n")


def stage(binary: Path, database: Path, profile: Path, destination: Path) -> None:
    """@brief Keep all outputs outside the Steam installation and use only adapter-approved values."""
    if binary.name != "BatmanAK.exe" or hashlib.sha256(binary.read_bytes()).hexdigest() != DIGEST:
        raise ValueError("Expected BatmanAK.exe from Steam 13250859")
    if destination.resolve().is_relative_to(binary.resolve().parents[2]):
        raise ValueError("Choose an isolated output directory outside the installation")
    plan = resolve(profile)
    language = plan["settings"]["knight.captionLanguage"]
    validate_catalog(database, {1: "pt-BR", 2: "en"}[language])
    destination.mkdir()
    file = destination / "plan.json"
    write(file, plan)
    bridge = MODULE / "adapters/HelenHook/bin/Release/net10.0/HelenHook.dll"
    result = subprocess.run(["dotnet", bridge, "knight-preview", file],
                            check=True, stdout=subprocess.PIPE, encoding="utf-8")
    settings = json.loads(result.stdout)
    if set(settings) != set(OPTIONS) or any(type(value) is not int for value in settings.values()):
        raise ValueError("Unexpected Knight adapter output")
    write(destination / "runtime.json", settings)
    shutil.copyfile(database, destination / "captions.db")
    print(" ".join(str(settings[key]) for key in OPTIONS))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("database", type=Path)
    parser.add_argument("profile", type=Path)
    parser.add_argument("destination", type=Path)
    options = parser.parse_args()
    stage(options.binary, options.database, options.profile, options.destination)
