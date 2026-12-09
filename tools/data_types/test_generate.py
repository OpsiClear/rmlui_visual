import ast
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
        self.assertEqual(len(generated.CANONICAL_TYPE_IDS), 42)
        for expected in ("cube", "box", "mesh", "glb", "point_cloud", "gaussian_splats",
                         "line_segments", "frame", "grid", "image", "label",
                         "camera_frustum", "light_directional", "gui_folder", "gui_slider",
                         "scene_environment", "scene_fog", "viewport_post_fx",
                         "scene_camera", "gui_plot", "gui_image", "gui_range_slider", "gui_scatter",
                         "gui_channel_list", "gui_file_picker"):
            self.assertIn(expected, generated.SCENE_TYPES)

    def test_generated_sdk_builders_cover_all_types(self) -> None:
        ts_src = (MODULE.ROOT / "web/src/sdk/generatedBuilders.ts").read_text(encoding="utf-8")
        py_tree = ast.parse(
            (MODULE.ROOT / "bindings/python/rmlui_visual/_generated_api.py").read_text(encoding="utf-8"),
        )
        py_methods: dict[str, set[str]] = {}
        for node in py_tree.body:
            if isinstance(node, ast.ClassDef):
                py_methods[node.name] = {
                    stmt.name for stmt in node.body if isinstance(stmt, ast.FunctionDef)
                }

        sys.path.insert(0, str(MODULE.ROOT / "bindings/python/rmlui_visual"))
        try:
            import _generated_types as generated_types
        finally:
            sys.path.pop(0)

        for tid, entry in generated_types.SCENE_TYPES.items():
            stem = MODULE._sdk_method_stem(tid)
            py_method = f"add_{stem}"
            ts_method = f"add{MODULE._snake_to_pascal(stem)}"
            cls_name = "GeneratedGuiApiMixin" if entry["category"] == "gui" else "GeneratedSceneApiMixin"
            self.assertIn(py_method, py_methods.get(cls_name, set()), f"Missing Python builder {py_method} for {tid}")
            self.assertIn(f"  {ts_method}(", ts_src, f"Missing TS builder {ts_method} for {tid}")


if __name__ == "__main__":
    unittest.main()
