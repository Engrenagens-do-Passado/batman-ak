"""@brief Verify normalized Knight preview preferences and rejection of incompatible data."""

import sqlite3
import unittest
from contextlib import closing
from unittest.mock import patch

from stage_preview import MODULE, resolve, validate_catalog


class KnightPreviewTests(unittest.TestCase):
    """@brief Use the built CLI and in-memory catalogs. No installed games or writable Steam folders are needed."""

    def test_profiles(self):
        """@brief Both portable profiles must retain their own language and appearance."""
        portuguese = resolve(MODULE / "examples/profiles/legendas.json")
        english = resolve(MODULE / "examples/profiles/preview-en.json")
        self.assertEqual(portuguese["context"]["mode"], "caption_preview")
        self.assertEqual(portuguese["settings"], {
            "knight.captionLanguage": 1, "knight.names": 1, "knight.size": 2, "knight.colors": 1, "knight.background": 3
        })
        self.assertEqual(english["settings"], {
            "knight.captionLanguage": 2, "knight.names": 1, "knight.size": 3, "knight.colors": 0, "knight.background": 4
        })

    def test_unsupported_preferences(self):
        """@brief A motion-only request cannot silently generate a usable subtitle configuration."""
        with self.assertRaises(ValueError):
            resolve(MODULE / "examples/profiles/movimento.json")

    def test_catalog(self):
        """@brief Both native and legacy imports must contain exactly one matching sample at zero."""
        for variant in ["valid", "native", "wrong-title", "missing-locale", "wrong-credit", "ambiguous", "delayed"]:
            with self.subTest(variant=variant), closing(sqlite3.connect(":memory:")) as db:
                db.executescript("""
                    CREATE TABLE game(title_id,build_id);
                    INSERT INTO game VALUES('batman-arkham-knight','steam-13250859');
                    CREATE TABLE localized_cue(name,locale,event_id,start_ms,end_ms);
                    INSERT INTO localized_cue VALUES('Batman','en','dialogue:Ace.upk#2498',0,NULL);
                """)
                if variant == "wrong-title":
                    db.execute("UPDATE game SET title_id='batman-arkham-city'")
                elif variant == "missing-locale":
                    db.execute("UPDATE localized_cue SET locale='fr'")
                elif variant == "native":
                    db.execute("UPDATE localized_cue SET name=NULL")
                elif variant == "wrong-credit":
                    db.execute("UPDATE localized_cue SET name='Joker'")
                elif variant == "delayed":
                    db.execute("UPDATE localized_cue SET start_ms=500")
                elif variant == "ambiguous":
                    db.execute("INSERT INTO localized_cue SELECT * FROM localized_cue")
                with patch("stage_preview.sqlite3.connect", return_value=db) as connect:
                    if variant in ("valid", "native"):
                        validate_catalog(MODULE / "package.json", "en")
                    else:
                        with self.assertRaises(ValueError):
                            validate_catalog(MODULE / "package.json", "en")
                    self.assertTrue(connect.call_args.args[0].endswith("?mode=ro"))


if __name__ == "__main__":
    unittest.main()
