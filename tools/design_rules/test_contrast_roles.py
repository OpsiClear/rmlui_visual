import json
import types
import unittest

import contrast_roles as cr
import generate_profile as gen

TYPES = ("Dark", "Light", "HighContrastDark", "HighContrastLight")


def lit(r, g, b, a=1.0):
    return ("literal", r, g, b, a)


def same(value):
    return (value,) * 4


def colors(defined=None, registry=None, unset=None, theme_type="Dark"):
    """One synthetic theme's colours: what the theme defines, the registry defaults, and unset_colors."""
    theme = types.SimpleNamespace(function="synthetic", label="Synthetic", type=theme_type,
                                  colors=dict(defined or {}))
    return cr.ThemeColors(registry or {}, theme, {entry["id"]: entry for entry in unset or []})


# design_tokens.cpp:235-263, transcribed: a port that drops a candidate or a paper no longer agrees
RING_SURFACES = ("editor.background", "sideBar.background", "panel.background", "menu.background",
                 "quickInput.background", "input.background", "activityBar.background", "statusBar.background",
                 "titleBar.activeBackground", "editorGroupHeader.tabsBackground", "notifications.background",
                 "editorWidget.background", "dropdown.background")
NATIVE_ROLES = {
    "input-border": (("input.border", "descriptionForeground", "foreground"),
                     [("input.background",), ("dropdown.background",), ("dropdown.listBackground",),
                      ("menu.background",), ("editorWidget.background",), ("sideBar.background",),
                      ("panel.background",), ("quickInput.background",),
                      ("list.hoverBackground", "quickInput.background"), ("editor.background",)], 3, False),
    "focus-ring": (("focusBorder", "foreground"),
                   [(surface,) for surface in RING_SURFACES]
                   + [(fill, surface) for fill in ("list.hoverBackground", "list.focusBackground",
                                                   "list.activeSelectionBackground", "list.inactiveSelectionBackground")
                      for surface in ("sideBar.background", "editor.background", "panel.background")]
                   + [("list.hoverBackground", "quickInput.background"), ("button.secondaryBackground",),
                      ("button.secondaryHoverBackground",)]
                   + [("toolbar.hoverBackground", surface)
                      for surface in ("sideBar.background", "panel.background", "titleBar.activeBackground")],
                   3, True),
}


class ContrastRolesTest(unittest.TestCase):
    def test_picks_match_the_resolvers_shared_table(self):
        # the native and web resolvers are tested against this table, so agreeing with it is agreeing with them
        table = json.loads((gen.ROOT / "tests/parity/contrast_pairs.json").read_text(encoding="utf-8"))["roles"]
        for function in ("dark_2026", "light_2026", "high_contrast_dark", "high_contrast_light"):
            for role in ("input-border", "focus-ring"):
                with self.subTest(theme=function, role=role):
                    self.assertEqual(cr.pick(gen.MODEL_SRC, function, role).value,
                                     table[f"--workbench-contrast-{role}"][function.replace("_", "-")])

    def test_a_pick_carries_its_colour(self):
        border = cr.pick(gen.MODEL_SRC, "dark_2026", "input-border")
        self.assertEqual((border.value, border.rgba), ("var(--vscode-descriptionForeground)", (140, 140, 140, 1.0)))
        ring = cr.pick(gen.MODEL_SRC, "dark_2026", "focus-ring")   # translucent focusBorder, made solid
        self.assertEqual((ring.value, ring.rgba), ("#3994bcff", (57, 148, 188, 1.0)))

    def test_unknown_role_or_theme_is_named(self):
        with self.assertRaisesRegex(ValueError, "no-such-role"):
            cr.pick(gen.MODEL_SRC, "dark_2026", "no-such-role")
        with self.assertRaisesRegex(ValueError, "no_such_theme"):
            cr.pick(gen.MODEL_SRC, "no_such_theme", "focus-ring")

    def test_the_role_tables_are_the_native_ones(self):
        for name, (candidates, papers, minimum, solid) in NATIVE_ROLES.items():
            with self.subTest(role=name):
                role = cr.ROLES[name]
                self.assertEqual((role.candidates, list(role.papers), role.minimum, role.solid),
                                 (candidates, papers, minimum, solid))
        self.assertEqual(len(NATIVE_ROLES["focus-ring"][1]), 31)


class RegistryKindsTest(unittest.TestCase):
    """color_theme.cpp Resolver::evaluate, one kind at a time."""

    def resolve(self, value, **theme):
        return colors(registry={"probe": same(value)}, **theme)["probe"]

    def test_literal_and_reference(self):
        self.assertEqual(self.resolve(lit(1, 2, 3, 0.5)), (1, 2, 3, 0.5))
        self.assertEqual(self.resolve(("reference", "target"), defined={"target": lit(9, 8, 7)}), (9, 8, 7, 1.0))

    def test_transparent_scales_alpha_and_opacity_sets_it(self):
        self.assertEqual(self.resolve(("transparent", lit(10, 20, 30, 0.8), 0.5)), (10, 20, 30, 0.4))
        self.assertEqual(self.resolve(("opacity", lit(10, 20, 30, 0.8), 0.25)), (10, 20, 30, 0.25))
        self.assertEqual(self.resolve(("transparent", ("reference", "nothing"), 0.5)), cr.TRANSPARENT)

    def test_one_of_takes_the_first_colour(self):
        value = ("one_of", (("reference", "nothing"), lit(1, 2, 3), lit(4, 5, 6)))
        self.assertEqual(self.resolve(value), (1, 2, 3, 1.0))

    def test_if_defined_then_else_asks_the_theme(self):
        value = ("if_defined_then_else", "flag", lit(1, 1, 1), lit(2, 2, 2))
        self.assertEqual(self.resolve(value, defined={"flag": lit(0, 0, 0)}), (1, 1, 1, 1.0))
        self.assertEqual(self.resolve(value), (2, 2, 2, 1.0))

    def test_opaque_composites_over_an_opaque_background_only(self):
        self.assertEqual(self.resolve(("opaque", lit(255, 0, 0, 0.5), lit(0, 0, 255))), (127, 0, 127, 1.0))
        self.assertEqual(self.resolve(("opaque", lit(255, 0, 0, 0.5), lit(0, 0, 255, 0.5))), (255, 0, 0, 0.5))

    def test_mix_moves_from_the_colour_toward_the_other(self):
        self.assertEqual(self.resolve(("mix", lit(0, 0, 0), lit(200, 100, 50), 0.25)), (50, 25, 12, 1.0))
        self.assertEqual(self.resolve(("mix", lit(0, 0, 0), lit(200, 100, 50), None)), (100, 50, 25, 1.0))
        self.assertEqual(self.resolve(("mix", ("reference", "nothing"), lit(200, 100, 50), None)), (100, 50, 25, 0.5))

    def test_each_theme_type_takes_its_own_default(self):
        registry = {"probe": tuple(lit(index, 0, 0) for index in range(4))}
        for index, theme_type in enumerate(TYPES):
            with self.subTest(theme_type=theme_type):
                self.assertEqual(colors(registry=registry, theme_type=theme_type)["probe"], (index, 0, 0, 1.0))

    def test_the_theme_wins_and_a_cycle_resolves_to_nothing(self):
        self.assertEqual(colors(defined={"probe": lit(7, 7, 7)}, registry={"probe": same(lit(1, 1, 1))})["probe"],
                         (7, 7, 7, 1.0))
        cycle = colors(registry={"a": same(("reference", "b")), "b": same(("reference", "a"))})
        self.assertEqual(cycle["a"], cr.TRANSPARENT)

    def test_an_unported_kind_is_named(self):
        with self.assertRaisesRegex(ValueError, "probe: its synthetic registry default uses darken"):
            self.resolve(("darken", lit(1, 1, 1), 0.1))


class ShownColourTest(unittest.TestCase):
    """design_tokens.cpp shown_color and append_view_colors' color()."""

    UNSET = [{"id": "probe", "shows": ["plain", "fallback"], "high_contrast": ["contrast"]}]

    def test_an_unset_colour_shows_its_first_defined_candidate(self):
        shown = colors(defined={"fallback": lit(5, 5, 5)}, unset=self.UNSET)
        self.assertEqual((shown.shown("probe"), shown["probe"]), ("fallback", (5, 5, 5, 1.0)))

    def test_high_contrast_themes_look_at_their_own_list_first(self):
        defined = {"contrast": lit(1, 1, 1), "plain": lit(2, 2, 2)}
        self.assertEqual(colors(defined=defined, unset=self.UNSET, theme_type="HighContrastDark")["probe"],
                         (1, 1, 1, 1.0))
        self.assertEqual(colors(defined=defined, unset=self.UNSET, theme_type="Dark")["probe"], (2, 2, 2, 1.0))

    def test_the_dropdown_list_follows_the_dropdown(self):
        self.assertEqual(colors(defined={"dropdown.background": lit(3, 3, 3)})["dropdown.listBackground"],
                         (3, 3, 3, 1.0))

    def test_a_colour_with_nothing_to_show_is_transparent_black(self):
        self.assertEqual(colors(unset=self.UNSET)["probe"], cr.TRANSPARENT)


class ChooseTest(unittest.TestCase):
    """design_tokens.cpp role_on over synthetic papers."""

    def test_compositing_truncates_and_luminance_rounds_to_four_places(self):
        self.assertEqual(cr.over((255, 255, 255, 0.5), (0, 0, 0, 1.0)), (127, 127, 127, 1.0))
        self.assertEqual(cr.luminance((128, 128, 128, 1.0)), 0.2159)   # 0.215860… unrounded

    def test_a_paper_stacks_its_layers_over_the_editor_over_black(self):
        theme = colors(defined={"editor.background": lit(255, 255, 255, 0.5),
                                "top": lit(0, 0, 255, 0.5), "bottom": lit(255, 0, 0)})
        self.assertEqual(cr.paper(theme, ()), (127, 127, 127, 1.0))
        self.assertEqual(cr.paper(theme, ("top", "bottom")), (127, 0, 127, 1.0))

    def test_the_first_candidate_clearing_every_paper_wins(self):
        theme = colors(defined={"editor.background": lit(0, 0, 0), "light": lit(255, 255, 255),
                                "white": lit(255, 255, 255), "grey": lit(200, 200, 200), "clear": lit(0, 0, 0, 0)})
        dark_only = cr.Role(("clear", "white", "grey"), (("editor.background",),), 3)
        self.assertEqual(cr.choose(theme, dark_only), cr.Pick("var(--vscode-white)", (255, 255, 255, 1.0), "white"))
        both = cr.Role(("white", "grey"), (("editor.background",), ("light",)), 3)
        self.assertIsNone(cr.choose(theme, both).color_id)   # white fails on the light paper, grey on both

    def test_a_solid_role_retries_a_translucent_candidate_opaque(self):
        theme = colors(defined={"editor.background": lit(0, 0, 0), "faint": lit(255, 255, 255, 0.2),
                                "grey": lit(160, 160, 160)})
        papers = (("editor.background",),)
        self.assertEqual(cr.choose(theme, cr.Role(("faint", "grey"), papers, 3, solid=True)),
                         cr.Pick("#ffffffff", (255, 255, 255, 1.0), "faint"))
        self.assertEqual(cr.choose(theme, cr.Role(("faint", "grey"), papers, 3)).color_id, "grey")

    def test_with_no_candidate_white_or_black_reads_better(self):
        for grey, extreme in ((110, cr.WHITE), (119, cr.BLACK)):   # either side of the crossover
            with self.subTest(grey=grey):
                theme = colors(defined={"editor.background": lit(grey, grey, grey), "same": lit(grey, grey, grey)})
                chosen = cr.choose(theme, cr.Role(("same",), (("editor.background",),), 4.5))
                self.assertEqual((chosen.rgba, chosen.color_id), (extreme, None))
                self.assertEqual(chosen.value, "#ffffffff" if extreme == cr.WHITE else "#000000ff")


if __name__ == "__main__":
    unittest.main()
