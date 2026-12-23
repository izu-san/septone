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

    def test_first_sample_after_navigation_and_reentry(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            skin = root / "Luxe_Flat"
            skin.mkdir()
            Image.new("RGB", (12, 12), "red").save(skin / "red.png")
            fixture = Path(__file__).with_name("pulse.luaskin").read_text()
            source = 'local state=require("main_state")\n' + fixture.replace(
                "songlist=", """customTimers={{id=10001},{id=10002,timer=function()
                    if state.timer_is_off(10001) then state.set_timer(10001,state.time()) end
                    return state.time()
                end}},
                songlist="""
            ).replace('id="pulse",loop', 'id="pulse",timer=10001,loop')
            (skin / "music_select.luaskin").write_text(source)
            runs = [
                dict(scene="select", frames=[dict(name=str(t), ms=t) for t in (ms, ms + 10)])
                for ms in (999, 500)
            ]
            subprocess.run([capture, root, "2560", "1440"], cwd=root,
                           input=json.dumps(runs), text=True, check=True)
            for ms in (999, 500):
                self.assertEqual(json.loads((root / f"{ms}.json").read_text()), [])
                trace = json.loads((root / f"{ms}.objects.json").read_text())
                self.assertEqual([r["id"] for r in trace], ["title"])
                self.assertEqual(trace[0]["rgba"][3], 0)
                self.assertEqual(trace[0]["value"], "Eight taps")
                items = json.loads((root / f"{ms + 10}.json").read_text())
                self.assertEqual(items[0]["box"][0], 120)

    def test_grouped_number_dispatch(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            skin = root / "Luxe_Flat"
            skin.mkdir()
            Image.new("RGB", (100, 10), "red").save(skin / "red.png")
            (skin / "music_select.luaskin").write_text("""
                local row={dst={{x=0,y=0,w=1,h=1,a=0}}}
                return {type=5,w=1920,h=1080,
                    songlist={center=0,liston={row},listoff={row}},
                    source={{id=1,path="red.png"}},
                    text={{id="title",ref=12}},
                    value={{id="digits",src=1,x=0,y=0,w=100,h=10,
                        divx=10,digit=2,value=function() return 123 end}},
                    destination={{id="title",dst=row.dst},
                        {id="digits",dst={{x=10,y=20,w=10,h=10}}}}}
            """)
            subprocess.run([capture, root, "2560", "1440"], cwd=root,
                           input=json.dumps([dict(scene="select",
                               frames=[dict(name="digits", ms=0)])]),
                           text=True, check=True)
            trace = json.loads((root / "digits.objects.json").read_text())
            self.assertEqual([r["id"] for r in trace], ["title", "digits"])
            self.assertEqual(trace[1]["value"], "123")
            self.assertEqual(trace[1]["cell"], [20, 0, 10, 10, 30, 0, 10, 10])
            draws = json.loads((root / "digits.json").read_text())
            self.assertEqual([r["box"][0] for r in draws], [10, 20])

    def test_bitmap_font_pages_and_invalid_path(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            skin = root / "Luxe_Flat"
            skin.mkdir()
            Image.new("RGB", (24, 24), "red").save(skin / "first.png")
            Image.new("RGB", (12, 12), "blue").save(skin / "last.png")
            font = """info face="Test size=24 Regular" size=12 padding=0,0,0,0
common base=12 pages=2 packed=0
page id=0 file="first.png"
page id=1 file="last.png"
"""
            for c in set("Eight taps"):
                page = int(c == "E")
                font += (f"char id={ord(c)} x=0 y=0 width=12 height=12 "
                         f"xoffset=0 yoffset=0 xadvance=6 page={page}\n")
            (skin / "music_select.luaskin").write_text("""
                local hidden={dst={{x=0,y=0,w=1,h=1,a=0}}}
                return {type=5,w=1920,h=1080,
                  songlist={center=0,liston={hidden},listoff={hidden}},
                  font={{id=1,path="test.fnt"}},text={{id="title",font=1,size=12,ref=12}},
                  destination={{id="title",dst={{x=30,y=30,w=300,h=12}}}}}
            """)
            (skin / "bad.png").write_bytes(b"broken")
            for name, page in (("valid", "last.png"), ("invalid", "../last.png"),
                               ("corrupt", "bad.png"), ("lazy", "last.png")):
                source = font.replace("last.png", page)
                if name == "lazy":
                    source = source.replace("first.png", "bad.png")
                (skin / "test.fnt").write_text(source)
                run = subprocess.run(
                    [capture, root, "2560", "1440"], cwd=root, text=True, check=True,
                    input=json.dumps([dict(scene="select", frames=[dict(name=name, ms=0)])]),
                    capture_output=True,
                )
                if name in ("corrupt", "lazy"):
                    self.assertIn("Cannot decode bitmap page", run.stderr)
                if name == "lazy":
                    self.assertNotIn("Cannot load bitmap font", run.stderr)
                if name in ("invalid", "corrupt"):
                    self.assertIn("Cannot load bitmap font", run.stderr)
            with Image.open(root / "valid.bmp") as image:
                # The higher page wins the overlap even though E comes first.
                self.assertGreater(image.getpixel((52, 1392))[2], 250)
                self.assertGreater(image.getpixel((60, 1392))[0], 250)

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

    def test_shared_backbuffer_samples(self):
        import shared

        # Samples from the pinned GL backbuffer. See README for reproduction.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            shared.prepare(root)
            shared.native(capture, root, root / "native")
            for t, x in ((0, None), (9, 700), (10, 715), (11, None), (20, 700)):
                objects = json.loads((root / f"native/probe-{t}.json").read_text())
                self.assertNotIn("missing", [o["id"] for o in objects])
                self.assertEqual(objects[-1]["rgba"], [0, 255, 0, 255])
                timer = [o["box"][0] for o in objects if o["box"][1] == 500
                         and o["box"][0] in (700, 715, 850) and o["box"][2] == 60]
                self.assertEqual(timer, [] if x is None else [x])
            with Image.open(root / "native/probe-10.bmp") as image:
                for x, y, expected in (
                    (80, 480, (173, 219, 255)),
                    (300, 480, (0, 64, 94)),
                    (340, 480, (6, 64, 94)),
                    (820, 480, (0, 0, 0)),
                    (860, 480, (6, 64, 90)),
                    (1340, 480, (0, 116, 86)),
                    (1380, 480, (27, 116, 86)),
                    (1860, 480, (0, 0, 0)),
                    (1900, 480, (28, 118, 83)),
                    (990, 740, (0, 255, 0)),
                    (700, 750, (65, 0, 0)),
                    (1541, 716, (44, 90, 133)),
                    (100, 1200, (113, 145, 147)),
                    (540, 1200, (135, 191, 214)),
                    (980, 1200, (135, 191, 214)),
                    (1420, 1200, (31, 71, 83)),
                    (1860, 1200, (149, 129, 77)),
                    (105, 1000, (44, 90, 133)),
                    (107, 1000, (35, 124, 150)),
                    (987, 1000, (31, 91, 118)),
                    (1065, 1000, (34, 136, 147)),
                    (1080, 1000, (40, 150, 161)),
                    (76, 270, (44, 90, 133)),
                ):
                    with self.subTest(x=x, y=y):
                        rgb = image.getpixel((x, y))
                        for v, ref in zip(rgb, expected):
                            self.assertLessEqual(abs(v - ref), 2, (rgb, expected))

    def test_row_label_does_not_tint_image(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            skin = root / "Luxe_Flat"
            skin.mkdir()
            Image.new("RGB", (12, 12), "white").save(skin / "white.png")
            (skin / "music_select.luaskin").write_text("""
                local row={id="tile",dst={{x=0,y=0,w=120,h=60,r=60,g=100,b=140}}}
                local label={id="title",dst={{x=180,y=0,w=320,h=24,r=255,g=0,b=0}}}
                return {type=5,w=1920,h=1080,
                    source={{id=1,path="white.png"}},
                    image={{id="tile",src=1,w=12,h=12}},
                    text={{id="title",ref=12}},
                    songlist={center=0,liston={row},listoff={row},text={label}},
                    destination={label,{id="tile",timer=21,
                        dst={{x=0,y=0,w=120,h=60,r=0,b=0}}}}}
            """)
            subprocess.run(
                [capture, root, "2560", "1440"],
                cwd=root,
                input=json.dumps([dict(scene="select", frames=[
                    dict(name="row", ms=0), dict(name="panel", ms=10, panel=1)
                ])]),
                text=True,
                check=True,
            )
            with Image.open(root / "row.bmp") as image:
                self.assertEqual(image.getpixel((40, 1400)), (60, 100, 140))

            with Image.open(root / "panel.bmp") as image:
                self.assertEqual(image.getpixel((40, 1400)), (0, 255, 0))

    def test_corrupt_skin_asset(self):
        import shared

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            shared.prepare(root)
            asset = root / "Luxe_Flat/atlas.png"
            asset.write_bytes(b"bad png")
            run = subprocess.run(
                [capture, root, "2560", "1440"],
                cwd=root,
                input=json.dumps([dict(scene="select", frames=shared.frames[:2])]),
                text=True,
                check=True,
                capture_output=True,
            )
            self.assertEqual(run.stderr.count("Cannot load skin PNG:"), 1)
            self.assertIn("atlas.png", run.stderr)
            self.assertEqual(asset.read_bytes(), b"bad png")

    def test_shared_text_bounds(self):
        import shared
        from PIL import ImageChops

        fonts = [
            Path("/usr/share/fonts/TTF/DejaVuSans.ttf"),
            Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"),
        ]
        font = next((p for p in fonts if p.exists()), None)
        if font is None:
            self.skipTest("DejaVu Sans is required for the GL metrics fixture")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            shared.prepare(root, font)
            shared.native(capture, root, root / "native")
            with Image.open(root / "native/probe-10.bmp") as image:
                background = Image.new("RGB", image.size, (44, 90, 133))
                ink = ImageChops.difference(image, background).getchannel("R")
                ink = ink.point(lambda n: 255 if n > 2 else 0)
                for i, right in enumerate((312, 200, 196)):
                    box = ink.crop((i * 800, 0, i * 800 + 780, 400)).getbbox()
                    self.assertIsNotNone(box)
                    for actual, expected in zip(box, (80, 271, right, 316)):
                        self.assertLessEqual(abs(actual - expected), 1, box)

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
            (root / "Luxe_Flat/music_select.luaskin").write_text("""
                local row={dst={{x=0,y=0,w=1,h=1,a=0}}}
                return {type=5,w=1920,h=1080,
                    songlist={center=0,liston={row},listoff={row}},
                    text={{id="title",ref=12}},
                    destination={{id="title",dst={{x=0,y=0,w=200,h=24}}},
                                 {id=-110,op={1},dst={{x=0,y=0,w=50,h=50}}}}}
            """)
            (decide / "decide.json").write_text(
                json.dumps(
                    {
                        "input": 700,
                        "fadeout": 500,
                        "scene": 3000,
                        "w": 1920, "h": 1080,
                        "source": [{"id": 1, "path": "../customize/decide_bg/*.png"}],
                        "image": [{"id": "bg", "src": 1}],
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
            Image.new("RGB", (8, 8), "blue").save(bg / "z.png")
            Image.new("RGB", (1, 1), "green").save(play / "fade.png")
            (play / "play7ac.luaskin").write_text("""
                local lanes={}
                for i=1,8 do lanes[i]={x=i*80,y=200,w=80,h=800} end
                return {type=0,w=1920,h=1080,note={dst=lanes},
                    source={{id=1,path="fade.png"}},image={{id="fade",src=1}},
                    destination={{id="fade",dst={{x=0,y=0,w=1920,h=1080}}}}}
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
                        if name == "skip-1202":
                            self.assertEqual(image.getpixel((1280, 720)), (0, 128, 0))
                        if name in {"skip-700", "cancel-700"}:
                            self.assertEqual(image.getpixel((1280, 720)), (65, 0, 0))
                            self.assertEqual(image.getpixel((800, 720)), (0, 0, 0))
                    ids = [
                        o["id"] for o in json.loads((root / f"{name}.json").read_text())
                    ]
                    if run["scene"] == "result" and name.endswith("-1502"):
                        self.assertEqual((root / f"{name}.scene").read_text(), "play\n0")
                        self.assertEqual(ids, ["fade"])
                        continue
                    if run["scene"] == "decide":
                        target = {"skip-1202": "play", "cancel-1202": "select"}.get(name, "decide")
                        clock = frame["ms"] * 1000 if target == "decide" else 0
                        self.assertEqual((root / f"{name}.scene").read_text(), f"{target}\n{clock}")
                        if target == "select":
                            self.assertEqual(ids, ["-110"])
                            continue
                        if target == "play":
                            self.assertEqual(ids, ["fade"])
                            continue
                    self.assertEqual(
                        ids,
                        {
                            "play": ["fade"],
                            "result": ["mainFrame"],
                            "decide": ["bg"],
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
