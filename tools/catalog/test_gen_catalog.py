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

    def test_go_swap_is_the_amerks_alone(self):
        self.assertEqual([t["id"] for t in REAL if t.get("goSwap")], ["ahl.roc"])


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

    def test_go_swap_must_be_a_boolean(self):
        self.one("goSwap must be true or false", goSwap="yes")
        self.one("goSwap must be true or false", goSwap=1)

    def test_id_must_make_a_name_in_the_firmware(self):
        for bad in ("nhl.c-hi", "nhl.CHI", "nhl.", "nhl.a.b"):
            self.one("id must be", id=bad)

    def test_more_colors_than_the_firmware_table_holds(self):
        self.one("1 to 3 stripes", stripes=["EB142D"] * 4)
        self.one("at most 2 pipes", pipe=[[24, "FFB400"], [26, "FFB400"], [28, "FFB400"]])


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


class Generate(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.catalog = os.path.join(tmp.name, "teams.json")
        self.output = os.path.join(tmp.name, "gen", "catalog.ts")
        self.firmware = os.path.join(tmp.name, "firmware")
        self.outputs = [self.output] + [os.path.join(self.firmware, *p) for p in
                        (("src", "gen", "catalog_gen.h"), ("src", "gen", "catalog_gen.cpp"), ("data", "teams.json"))]

    def run_main(self, argv, teams=None):
        if teams is not None:
            with open(self.catalog, "w", encoding="utf-8") as f:
                json.dump(teams, f)
        return quiet(argv, self.catalog, self.output, self.firmware)

    def test_check_fails_on_stale_or_missing_output(self):
        self.assertEqual(self.run_main(["--check"], REAL), 1)   # missing
        self.assertEqual(self.run_main([]), 0)
        self.assertEqual(self.run_main(["--check"]), 0)
        self.assertEqual(self.run_main(["--check"], REAL[:-1]), 1)   # stale

    def test_check_covers_every_output(self):
        self.assertEqual(self.run_main([], REAL), 0)
        for path in self.outputs:
            text = read(path)
            with open(path, "a", encoding="utf-8") as f:
                f.write("// edited by hand\n")
            self.assertEqual(self.run_main(["--check"]), 1, path)
            os.remove(path)
            self.assertEqual(self.run_main(["--check"]), 1, path)
            with open(path, "w", encoding="utf-8") as f:
                f.write(text)
            self.assertEqual(self.run_main(["--check"]), 0, path)

    def test_a_new_name_is_stale_although_the_relay_table_is_not(self):
        self.assertEqual(self.run_main([], REAL), 0)
        teams = copy.deepcopy(REAL)
        teams[0]["name"] = "Anaheim Mallards"
        self.assertEqual(g.render(teams), g.render(REAL))
        self.assertEqual(self.run_main(["--check"], teams), 1)

    def test_firmware_table(self):
        h, cpp = g.render_header(REAL), g.render_table(REAL)
        for name in ("NhlChi,", "NflBuf,", "AhlRoc,", "Bills = NflBuf,", "Sabres = NhlBuf,", "Amerks = AhlRoc,",
                     "None = 255", "TEAM_COUNT = 34;"):
            self.assertIn(name, h)
        self.assertIn('{"nhl.chi", "Chicago Blackhawks", "CHI", "HAWKS", League::Nhl, 0xCF0A2C, 0xEBEBEB, 0xEB142D, '
                      '0xEBEBEB, {0xEB142D, 0xFFB400, 0x00A03C}, 3, {{25, 0x00A03C}, {28, 0xFFB400}}, 2, false},', cpp)
        self.assertIn('{"ahl.roc", "Rochester Americans", "ROC", "AMERKS", League::Ahl, 0xEB142D, 0xEBEBEB, 0xEB142D, '
                      '0xEBEBEB, {0xEB142D, 0xEBEBEB, 0x0048EB}, 3, {{25, 0xEBEBEB}, {28, 0x0048EB}}, 2, true},', cpp)
        self.assertIn('{"nhl.ana", "Anaheim Ducks", "ANA", "DUCKS", League::Nhl, 0xF05A00, 0xFFC878, 0xFF6400, '
                      '0xEBEBEB, {0xFF6400, 0xD2AA64, 0xEBEBEB}, 3, {{0, 0}, {0, 0}}, 0, false},', cpp)

    def test_page_list(self):
        rows = json.loads(g.render_page(REAL))
        self.assertEqual(len(rows), 34)
        self.assertEqual([set(r) for r in rows], [{"id", "league", "name"}] * 34)
        self.assertEqual(rows, sorted(rows, key=lambda r: (r["league"], r["name"])))
        self.assertIn({"id": "nfl.buf", "league": "nfl", "name": "Buffalo Bills"}, rows)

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
