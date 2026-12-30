"""python3 -B tools/catalog/test_gen_catalog.py"""
import contextlib
import copy
import io
import json
import os
import tempfile
import unittest

import gen_catalog as g

REAL = g.load(g.CATALOG)


def team(team_id):
    return copy.deepcopy(next(t for t in REAL if t["id"] == team_id))


def quiet(*args, **kwargs):
    with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
        return g.main(*args, **kwargs)


class RealCatalog(unittest.TestCase):
    def test_passes_with_34_teams(self):
        g.validate(REAL)
        self.assertEqual(len(REAL), 34)
        self.assertEqual(sum(t["league"] == "nhl" for t in REAL), 32)
        self.assertEqual({t["id"] for t in REAL if t["league"] != "nhl"}, {"nfl.buf", "ahl.roc"})

    def test_nhl_ids_and_espn_codes(self):
        for t in REAL:
            if t["league"] == "nhl":
                self.assertEqual(t["id"], "nhl." + t["nhl"].lower())
        differ = {t["nhl"]: t["espn"] for t in REAL if t["league"] == "nhl" and t["nhl"] != t["espn"]}
        self.assertEqual(differ, {"LAK": "LA", "NJD": "NJ", "SJS": "SJ", "TBL": "TB", "UTA": "UTAH"})

    def test_checked_in_output_is_current(self):
        self.assertEqual(quiet(["--check"]), 0)


class Failures(unittest.TestCase):
    def fails(self, teams, team_id, reason):
        with self.assertRaises(g.CatalogError) as cm:
            g.validate(teams)
        self.assertIn(f"{team_id}: ", str(cm.exception))
        self.assertIn(reason, str(cm.exception))

    def one(self, reason, base="nhl.chi", **changes):
        t = team(base)
        t.update(changes)
        self.fails([t], t["id"], reason)

    def test_repeated_id(self):
        self.fails([team("nhl.chi"), team("nhl.chi")], "nhl.chi", "id repeats")

    def test_missing_keys(self):
        for base, key in (("nhl.chi", "short"), ("nhl.chi", "nhl"), ("nhl.chi", "espn"),
                          ("nfl.buf", "espnId"), ("nfl.buf", "espn"), ("ahl.roc", "ht")):
            t = team(base)
            del t[key]
            self.fails([t], base, f"missing {key}")

    def test_bad_hex(self):
        self.one("bad hex in bar", bar="CF0A2")
        self.one("bad hex in text", text="#EBEBEB")
        self.one("bad hex in a", a="eb142d")
        self.one("bad hex in stripes", stripes=["EB142D", "GGGGGG"])
        self.one("pipe", pipe=[[28, "FFF"]])

    def test_go_too_wide(self):
        self.one("'GO MAMMOTH' is", short="MAMMOTH")

    def test_abbr_too_wide(self):
        self.one("abbr 'MMM' is 23 px", abbr="MMM")

    def test_missing_glyph(self):
        self.one("panel font lacks", short="A&B")

    def test_pipe_over_lettering(self):
        self.one("overlaps the abbreviation", base="nhl.mtl", pipe=[[22, "0048EB"]])

    def test_contrast(self):
        self.one("contrast", bar="FFB400", text="000000")

    def test_dark_celebration_colors(self):
        self.one("a is too dark", a="000060")
        self.one("b is too dark", b="101010")

    def test_celebration_colors_too_close(self):
        self.one("too close", a="EB142D", b="EB5050")


class Generate(unittest.TestCase):
    def test_check_fails_on_stale_or_missing_output(self):
        with tempfile.TemporaryDirectory() as d:
            catalog, output = os.path.join(d, "teams.json"), os.path.join(d, "gen", "catalog.ts")
            with open(catalog, "w", encoding="utf-8") as f:
                json.dump(REAL, f)
            self.assertEqual(quiet(["--check"], catalog, output), 1)   # missing
            self.assertEqual(quiet([], catalog, output), 0)
            self.assertEqual(quiet(["--check"], catalog, output), 0)
            with open(catalog, "w", encoding="utf-8") as f:
                json.dump(REAL[:-1], f)
            self.assertEqual(quiet(["--check"], catalog, output), 1)   # stale

    def test_output_has_no_names_or_colors(self):
        out = g.render(REAL)
        self.assertNotIn("Blackhawks", out)
        self.assertNotIn("CF0A2C", out)

    def test_width_rule_matches_the_renderer(self):
        try:
            import render
        except ImportError:
            self.skipTest("Pillow not installed")
        for t in REAL:
            for s in (t["abbr"], "GO " + t["short"]):
                self.assertEqual(g.text_width(s), render.tw(s))


if __name__ == "__main__":
    unittest.main()
