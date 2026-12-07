from __future__ import annotations

from pathlib import Path

import numpy as np
import pytest

import rmlui_visual as rv


def _exercise_shared_api(client: rv.SessionClient, server_view: rv.Server) -> None:
    schema = client.schema()
    type_ids = {t["id"] for t in schema["types"]}
    assert {"cube", "box", "mesh", "point_cloud", "gaussian_splats", "gui_slider"}.issubset(type_ids)

    cube = client.scene.add_cube("Hero", position=(1.0, 2.0, 3.0), color="#ff5500")
    box = client.scene.add_box("Crate", dimensions=(2.0, 3.0, 4.0), parent=cube)
    assert client.contains(cube.id)
    assert client.contains(box.id)
    assert box.visible is True
    box.visible = False
    assert box.visible is False

    verts = np.array([[0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]], dtype=np.float32)
    faces = np.array([[0, 1, 2]], dtype=np.uint32)
    mesh = client.scene.add_mesh("Tri", vertices=verts, faces=faces, wireframe=True)
    reloaded_verts = mesh.get_array("vertices")
    reloaded_faces = mesh.get_array("faces")
    assert isinstance(reloaded_verts, np.ndarray) and np.array_equal(reloaded_verts, verts)
    assert isinstance(reloaded_faces, np.ndarray) and np.array_equal(reloaded_faces, faces)

    pts = np.array([[0.0, 0.0, 0.0], [3.0, 4.0, 5.0]], dtype=np.float32)
    cols = np.array([[255, 0, 0], [0, 255, 0]], dtype=np.uint8)
    cloud = client.scene.add_point_cloud("Cloud", points=pts, colors=cols, point_size=0.1)
    assert np.array_equal(cloud.get_array("points"), pts)
    assert np.array_equal(cloud.get_array("colors"), cols)

    splats = client.scene.add_gaussian_splats(
        "Splats",
        centers=pts,
        rgbs=np.ones((2, 3), dtype=np.float32),
        opacities=np.ones((2, 1), dtype=np.float32),
        covariances=np.ones((2, 6), dtype=np.float32),
    )
    frame = client.scene.add_frame("Axes", axes_length=1.2)
    grid = client.scene.add_grid("Floor", plane="xz")
    light = client.scene.add_directional_light("Sun", intensity=2.0)
    assert all(client.contains(h.id) for h in (splats, frame, grid, light))

    folder = client.gui.add_folder("Controls")
    slider = client.gui.add_slider("Exposure", min=0.0, max=4.0, step=0.1, initial_value=1.5, parent=folder)
    assert float(slider.value) == pytest.approx(1.5)
    slider.value = 2.75
    assert float(slider.value) == pytest.approx(2.75)

    # Stream overrides must NOT advance Document revision or touch UndoStack/modified on Server.
    rev_before = server_view.document_revision
    mod_before = server_view.modified
    live_pts = np.array([[9.0, 8.0, 7.0], [6.0, 5.0, 4.0]], dtype=np.float32)
    cloud.stream("points", live_pts)
    assert np.array_equal(cloud.get_array("points"), live_pts)
    assert server_view.document_revision == rev_before
    assert server_view.modified == mod_before
    cloud.clear_stream("points")
    assert np.array_equal(cloud.get_array("points"), pts)

    # Undo/redo works consistently.
    assert client.undo()
    assert float(slider.value) == pytest.approx(1.5)
    assert client.redo()
    assert float(slider.value) == pytest.approx(2.75)

    mesh.remove()
    assert not client.contains(mesh.id)


def test_embedded_server_parity_and_rvis_v3(tmp_path: Path) -> None:
    with rv.Server() as server:
        _exercise_shared_api(server, server)

        proj_file = tmp_path / "embedded.rvis-project"
        server.save_project(str(proj_file))
        assert proj_file.read_bytes()[:4] == b"RVIS"

        server.new_project()
        assert server.roots() == []
        server.open_project(str(proj_file))
        cloud_ids = [oid for oid, obj in server.objects().items() if obj["type"] == "point_cloud"]
        assert len(cloud_ids) == 1
        restored = rv.ObjectHandle(server, cloud_ids[0])
        pts = restored.get_array("points")
        assert isinstance(pts, np.ndarray) and pts.shape == (2, 3)


def test_remote_client_parity_with_auth_and_streams() -> None:
    with rv.Server(host="127.0.0.1", port=0, auth_token="py-token", serve=True) as server:
        with rv.connect(server.web_url, token="py-token") as remote:
            _exercise_shared_api(remote, server)
