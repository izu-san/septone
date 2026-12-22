import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from compare import compare
from PIL import Image


class Frames(unittest.TestCase):
    def test_framebuffer(self):
        from reference import load

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            state = {"name": "sample", "ms": 10}
            (root / "sample.tsv").write_text(
                "pulse\t160 160 320 240\t1 2 3 4\t255 255 255 255\tOQ==\n"
            )
            (root / "sample.scene").write_text(
                "skin/Luxe_Flat/music_select.luaskin\n10000\n2560 1440"
            )
            path = root / "sample.rgba"
            pixels = bytearray(2560 * 1440 * 4)
            pixels[:4] = bytes([255, 0, 0, 255])
            bottom = 2560 * 1439 * 4
            pixels[bottom : bottom + 4] = bytes([0, 0, 255, 255])
            path.write_bytes(pixels)
            scene, image, layers = load(root, state, "select")
            self.assertEqual(scene, "select")
            self.assertEqual(image.getpixel((0, 0)), (255, 0, 0))
            self.assertEqual(image.getpixel((0, 1439)), (0, 0, 255))
            self.assertEqual(layers[0]["box"], [120, 120, 240, 180])
            self.assertEqual(layers[0]["value"], "9")
            with self.assertRaises(ValueError):
                load(root, dict(state, ms=11), "select")
            with self.assertRaises(ValueError):
                load(root, state, "result")
            leaving = dict(state, command="leave")
            with self.assertRaises(ValueError):
                load(root, leaving, "result", True)
            (root / "sample.scene").write_text(
                "skin/Luxe_Flat/music_select.luaskin\n0\n2560 1440"
            )
            self.assertEqual(load(root, leaving, "result", True)[0], "select")
            path.write_bytes(b"")
            with self.assertRaises(ValueError):
                load(root, leaving, "result", True)

    def test_orientation_anchor(self):
        from reference import load
        from route import route

        anchors = [
            (scene, frame)
            for scene, frames in route()
            for frame in frames
            if frame["name"] == "song-999"
        ]
        self.assertEqual(len(anchors), 1)
        scene, state = anchors[0]
        self.assertEqual((scene, state["ms"]), ("select", 999))
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "song-999.scene").write_text(
                "skin/Luxe_Flat/music_select.luaskin\n999000\n2560 1440"
            )
            (root / "song-999.tsv").write_text(
                "clock\t160 160 320 240\t1 2 3 4\t255 255 255 255\tOQ==\n"
            )
            path = root / "song-999.rgba"
            image = Image.new("RGBA", (2560, 1440))
            red = (255, 0, 0, 255)
            for x in (None, 2236, 2267):
                if x is not None:
                    image.putpixel((x, 30), red)
                path.write_bytes(image.tobytes())
                with self.assertRaisesRegex(ValueError, "orientation"):
                    load(root, state, scene)
            image.putpixel((2240, 30), red)
            path.write_bytes(image.tobytes())
            load(root, state, scene)
            path.write_bytes(image.transpose(Image.Transpose.FLIP_TOP_BOTTOM).tobytes())
            with self.assertRaisesRegex(ValueError, "orientation"):
                load(root, state, scene)

    def test_viewport(self):
        from route import sizes

        self.assertEqual(sizes, [(2560, 1440)])

    def test_renderer(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            skin = root / "Luxe_Flat"
            skin.mkdir()
            entry = skin / "music_select.luaskin"
            fixture = Path(__file__).with_name("pulse.luaskin").read_text()
            Image.new("RGB", (12, 12), "red").save(skin / "red.png")
            times = (9, 10, 11, 15, 19, 20, 21)
            runs = [
                {
                    "scene": "select",
                    "frames": [{"ms": t, "name": str(t)} for t in times],
                }
            ]
            from route import route

            entry.write_text(fixture)
            folders = next(frames for scene, frames in route() if "nav" in frames[0])
            subprocess.run(
                [capture, root, "2560", "1440"],
                cwd=root,
                input=json.dumps([{"scene": "select", "frames": folders}]),
                text=True,
                check=True,
            )
            for change in ("", "shift", "hide", "timer"):
                source = fixture
                if change == "shift":
                    source = source.replace("x=120", "x=126")
                elif change == "hide":
                    source = source.replace("time=10", "time=10,a=0")
                elif change == "timer":
                    source = source.replace("time=10", "time=11")
                entry.write_text(source)
                output = root / (change or "original")
                output.mkdir()
                subprocess.run(
                    [capture, root, "2560", "1440"],
                    cwd=output,
                    input=json.dumps(runs),
                    text=True,
                    check=True,
                )
                for t in times:
                    expected = Image.new("RGB", (2560, 1440), (0, 0, 0))
                    objects = []
                    if 10 <= t <= 20:
                        x = 12 * t
                        expected.paste(
                            "red", (x * 4 // 3, 1040, x * 4 // 3 + 320, 1280)
                        )
                        objects.append(
                            {
                                "id": "pulse",
                                "box": [x, 120, 240, 180],
                                "cell": [0, 0, 12, 12],
                                "value": "",
                                "rgba": [255] * 4,
                            }
                        )
                    with Image.open(output / f"{t}.bmp") as image:
                        diff = compare(
                            expected,
                            objects,
                            image.convert("RGB"),
                            json.loads((output / f"{t}.json").read_text()),
                        )
                    if not change:
                        self.assertEqual(diff, {}, t)
                    elif t == 10:
                        self.assertIn("pixels", diff)
                        self.assertIn(
                            "changed" if change == "shift" else "missing", diff
                        )

    def test_sprite_composition(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            skin = root / "Luxe_Flat"
            skin.mkdir()
            fixture = Path(__file__).with_name("pulse.luaskin").read_text()
            Image.new("RGB", (12, 12), "white").save(skin / "red.png")
            layers = """
                {id="pulse",dst={{x=0,y=0,w=600,h=600,r=20,g=40,b=60}}},
                {id="pulse",center=1,loop=-1,dst={
                   {x=300,y=150,w=150,h=75,r=220,g=0,b=0,a=128,
                    clip_x=225,clip_y=150,clip_w=30,clip_h=150},
                   {time=20,angle=180,clip_w=60}}},
                {id="pulse",blend=2,dst={{x=225,y=150,w=45,h=45,r=0,g=80,b=0,a=128}}}
            """
            source = fixture[: fixture.index('{id="pulse",loop')] + layers + "}}"
            (skin / "music_select.luaskin").write_text(source)
            subprocess.run(
                [capture, root, "2560", "1440"],
                cwd=root,
                input=json.dumps(
                    [{"scene": "select", "frames": [{"ms": 10, "name": "mix"}]}]
                ),
                text=True,
                check=True,
            )
            with Image.open(root / "mix.bmp") as image:
                for x, y, expected in (
                    (350, 300, (120, 20, 30)),
                    (350, 230, (120, 60, 30)),
                    (370, 300, (20, 40, 60)),
                    (410, 230, (20, 40, 60)),
                ):
                    for actual, target in zip(image.getpixel((x, 1440 - y)), expected):
                        self.assertLessEqual(abs(actual - target), 2, (x, y))

    def test_stages(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            decide = root / "Luxe_Flat/decide"
            bg = root / "Luxe_Flat/customize/decide_bg"
            play = root / "WMII_FHD/play"
            result = root / "WMII_FHD/result"
            for directory in (decide, bg, play, result):
                directory.mkdir(parents=True)
            (decide / "decide.json").write_text(
                json.dumps(
                    {
                        "input": 700,
                        "fadeout": 500,
                        "scene": 3000,
                        "source": [{"path": "../customize/decide_bg/*.png"}],
                        "destination": [
                            {
                                "id": "bg",
                                "dst": [
                                    {
                                        "x": 0, "y": 0, "w": 1920, "h": 1080,
                                        "r": 128, "a": 128,
                                        "clip_x": 900, "clip_y": 0,
                                        "clip_w": 200, "clip_h": 1080,
                                    }
                                ],
                            }
                        ],
                    }
                )
            )
            Image.new("RGB", (1920, 1080), "red").save(bg / "red.png")
            (play / "play7ac.luaskin").write_text("""
                local lanes={}
                for i=1,8 do lanes[i]={x=i*80,y=200,w=80,h=800} end
                return {type=0,w=1920,h=1080,note={dst=lanes},destination={}}
            """)
            (result / "result.luaskin").write_text("""
                return {type=7,w=1920,h=1080,input=500,fadeout=1000,
                  destination={{id="mainFrame",dst={{x=20,y=10,w=40,h=60}}}}}
            """)
            from route import route

            runs = []
            for scene, frames in route():
                if frames[0]["name"] in {
                    "skip-700",
                    "cancel-700",
                    "retry-501",
                    "reroll-501",
                }:
                    runs.append({"scene": scene, "frames": frames})
                elif frames[0]["name"] == "load-0":
                    runs.append({"scene": scene, "frames": [frames[-1]]})
            subprocess.run(
                [capture, root, "2560", "1440"],
                cwd=root,
                input=json.dumps(runs),
                text=True,
                check=True,
            )
            for run in runs:
                for frame in run["frames"]:
                    name = frame["name"]
                    with Image.open(root / f"{name}.bmp") as image:
                        self.assertEqual(image.size, (2560, 1440))
                        if name in {"skip-700", "cancel-700"}:
                            self.assertEqual(image.getpixel((1280, 720)), (64, 0, 0))
                            self.assertEqual(image.getpixel((800, 720)), (0, 0, 0))
                    ids = [
                        o["id"] for o in json.loads((root / f"{name}.json").read_text())
                    ]
                    self.assertEqual(
                        ids,
                        {
                            "play": [f"lane{i}" for i in range(1, 9)],
                            "result": ["mainFrame"],
                            "decide": ["background"],
                        }[run["scene"]],
                    )

    def test_controls(self):
        a = Image.new("RGB", (12, 9))
        b = a.copy()
        b.putpixel((11, 8), (2, 0, 0))
        top = {"id": "top", "box": [0, 0, 3, 3], "cell": [0, 0, 1, 1], "value": 1}
        bottom = dict(top, id="base")
        layers = [bottom, top]
        self.assertFalse(compare(a, layers, b, layers))
        b.putpixel((11, 8), (3, 0, 0))
        self.assertEqual(compare(a, layers, b, layers), {"pixels": {"2,2": 1}})
        for field, value in (
            ("box", [2, 0, 3, 3]),
            ("box", [0]),
            ("cell", [1, 0, 1, 1]),
            ("value", 2),
        ):
            self.assertIn(
                field,
                compare(a, layers, a, [bottom, dict(top, **{field: value})])["changed"][
                    "top#1"
                ],
            )
        self.assertIn("order", compare(a, layers, a, layers[::-1]))
        self.assertEqual(compare(a, layers, a, [bottom]), {"missing": ["top#1"]})
        self.assertEqual(compare(a, layers, a, layers + [top]), {"extra": ["top#2"]})


if __name__ == "__main__":
    capture = sys.argv.pop(1)
    unittest.main()
