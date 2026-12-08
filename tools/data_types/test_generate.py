import importlib.util
from pathlib import Path
import sys
import unittest


HERE = Path(__file__).resolve().parent
SPEC = importlib.util.spec_from_file_location("data_types_generate", HERE / "generate.py")
assert SPEC is not None and SPEC.loader is not None
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class DataTypesGeneratorTest(unittest.TestCase):
    def test_generated_files_up_to_date(self) -> None:
        self.assertEqual(MODULE.main(["--check"]), 0)

    def test_expected_canonical_types_present(self) -> None:
        sys.path.insert(0, str(MODULE.ROOT / "bindings/python/rmlui_visual"))
        try:
            import _generated_types as generated
        finally:
            sys.path.pop(0)
        self.assertEqual(len(generated.CANONICAL_TYPE_IDS), 38)
        for expected in ("cube", "box", "mesh", "glb", "point_cloud", "gaussian_splats",
                         "line_segments", "frame", "grid", "image", "label",
                         "camera_frustum", "light_directional", "gui_folder", "gui_slider",
                         "scene_environment", "scene_fog", "viewport_post_fx",
                         "scene_camera", "gui_plot", "gui_image"):
            self.assertIn(expected, generated.SCENE_TYPES)


if __name__ == "__main__":
    unittest.main()
