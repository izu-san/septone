package bms.player.beatoraja;

import bms.player.beatoraja.MainState.MainStateType;
import bms.player.beatoraja.play.BMSPlayer;
import bms.player.beatoraja.select.MusicSelector;
import bms.player.beatoraja.select.bar.*;
import bms.player.beatoraja.skin.*;
import bms.player.beatoraja.song.SongData;
import bms.player.beatoraja.song.SQLiteSongDatabaseAccessor;
import com.badlogic.gdx.Gdx;
import com.badlogic.gdx.backends.lwjgl3.*;
import com.badlogic.gdx.graphics.g2d.TextureRegion;
import com.badlogic.gdx.utils.JsonReader;
import com.badlogic.gdx.utils.JsonValue;
import com.badlogic.gdx.utils.ScreenUtils;
import java.nio.file.*;
import java.util.*;

public class Frames extends com.badlogic.gdx.ApplicationAdapter {
  MainController app;
  public void create() {
    app.create();
  }
  static Path chart = Path.of("songs/Folder/Seven/taps.bms").toAbsolutePath();
  static long us;
  public static float delta;
  public static final Random gaugeRandom = new Random(42);
  static final Map<Integer, String> skins =
      Map.of(0, "WMII_FHD/play/play7ac.luaskin", 5, "Luxe_Flat/music_select.luaskin", 6,
          "Luxe_Flat/decide/decide.json", 7, "WMII_FHD/result/result.luaskin");

  static Frames engine() throws Exception {
    Config c = new Config();
    c.validate();
    c.setResolution(Resolution.WQHD);
    c.setEnableIpfs(false);
    c.setTableURL(new String[0]);
    c.setUpdatesong(false);
    c.setUseSongInfo(false);
    c.setPlayername("player1");
    c.setBmsroot(new String[] {Path.of("songs").toAbsolutePath().toString()});
    PlayerConfig.init(c);
    PlayerConfig p = new PlayerConfig();
    p.setId("player1");
    p.validate();
    c.setPrepareFramePerSecond(0);
    p.setRandom(2);
    p.setGauge(2);
    var v = p.getPlayConfig(bms.model.Mode.BEAT_7K).getPlayconfig();
    v.setFixhispeed(3);
    v.setDuration(500);
    v.setEnablelanecover(true);
    v.setLanecover(.2f);
    v.setEnablelift(false);
    skins.forEach((k, path) -> p.getSkin()[k] = new SkinConfig("skin/" + path));
    var db = new SQLiteSongDatabaseAccessor(c.getSongpath(), c.getBmsroot());
    db.updateSongDatas(null, c.getBmsroot(), true, null);
    return new Frames(c, p, db);
  }
  Frames(Config c, PlayerConfig p, SQLiteSongDatabaseAccessor db) {
    app = new MainController(null, c, p, BMSPlayerMode.PLAY, true, db);
  }
  public static void main(String[] args) throws Exception {
    var cfg = new Lwjgl3ApplicationConfiguration();
    cfg.setWindowedMode(2560, 1440);
    cfg.setDecorated(false);
    cfg.useVsync(false);
    cfg.setForegroundFPS(0);
    new Lwjgl3Application(engine(), cfg);
  }
  public static final Map<SkinObject, String> ids = new IdentityHashMap<>();
  public static final List<SkinObject> drawn = new ArrayList<>();
  static Object field(Object o, Class<?> c, String name) throws Exception {
    var f = c.getDeclaredField(name);
    f.setAccessible(true);
    return f.get(o);
  }
  static String cell(TextureRegion t) {
    return t == null ? "0 0 -1 -1"
                     : t.getRegionX() + " " + t.getRegionY() + " " + t.getRegionWidth() + " "
            + t.getRegionHeight();
  }
  void save(String name, String command, long requested) throws Exception {
    if (!name.matches("[a-z0-9-]+"))
      throw new IllegalArgumentException("capture name");
    var skin = app.getCurrentState().getSkin();
    String path = skin.header.getPath().toString();
    int w = Gdx.graphics.getBackBufferWidth(), h = Gdx.graphics.getBackBufferHeight();
    int expected = switch (scene) {
      case "select" -> 5;
      case "decide" -> 6;
      case "play" -> 0;
      case "result" -> 7;
      default -> -1;
    };
    int next = switch (command) {
      case "retry", "reroll", "play" -> 0;
      case "leave" -> 5;
      default -> expected;
    };
    if (w != 2560 || h != 1440
        || !(path.equals("skin/" + skins.get(expected)) || path.equals("skin/" + skins.get(next))))
      throw new IllegalStateException(name + " " + path + " " + w + "x" + h);
    long observed = app.getTimer().getNowMicroTime();
    if (observed != (path.equals("skin/" + skins.get(expected)) ? requested : 0) || drawn.isEmpty())
      throw new IllegalStateException("empty trace or unexpected scene time");
    Files.write(
        Path.of("images/" + name + ".rgba"), ScreenUtils.getFrameBufferPixels(0, 0, w, h, true));
    try (var out = Files.newBufferedWriter(Path.of("images/" + name + ".tsv"))) {
      for (var obj : drawn) {
        var r = obj.region;
        var c = obj.color;
        String value = "";
        String src = cell(null);
        if (obj instanceof SkinImage)
          src = cell((TextureRegion) field(obj, SkinImage.class, "currentImage"));
        if (obj instanceof SkinText)
          value = String.valueOf(field(obj, SkinText.class, "text"));
        if (obj instanceof SkinNumber) {
          value = String.valueOf(field(obj, SkinNumber.class, "value"));
          var cells = (TextureRegion[]) field(obj, SkinNumber.class, "currentImages");
          src = String.join(" ", Arrays.stream(cells).map(Frames::cell).toList());
        }
        out.write(ids.getOrDefault(obj, obj.getClass().getSimpleName()) + "\t" + r.x + " " + r.y
            + " " + r.width + " " + r.height + "\t" + src + "\t" + Math.round(255 * c.r) + " "
            + Math.round(255 * c.g) + " " + Math.round(255 * c.b) + " " + Math.round(255 * c.a)
            + "\t"
            + Base64.getEncoder().encodeToString(
                value.getBytes(java.nio.charset.StandardCharsets.UTF_8))
            + "\n");
      }
    }
    Files.writeString(
        Path.of("images/" + name + ".scene"), path + "\n" + observed + "\n" + w + " " + h);
    System.err.println("CAP " + name + " " + path + " " + drawn.size());
  }
  String scene;
  boolean fail;
  List<long[]> presses = new ArrayList<>();
  int index;
  void tick(long time) {
    delta = Math.min(1 / 30f, Math.max(0, time - us) / 1000000f);
    us = time;
    app.getTimer().update();
    if (app.getCurrentState() instanceof BMSPlayer game && app.getTimer().isTimerOn(41)) {
      long song = app.getTimer().getNowMicroTime(41);
      while (index < presses.size() && presses.get(index)[1] <= song) {
        long[] e = presses.get(index++);
        app.getInputProcessor().setKeyState((int) e[0], true, e[1]);
        game.getJudgeManager().update(e[1]);
      }
      game.getJudgeManager().update(song);
    }
    drawn.clear();
    app.render();
  }
  void setup(JsonValue run) throws Exception {
    scene = run.getString("scene");
    var first = run.get("frames").child;
    fail = first.getBoolean("fail", false);
    if (scene.equals("select")) {
      var selector = (MusicSelector) app.getCurrentState();
      var bars = selector.getBarManager();
      var data = app.getSongDatabase().getSongDatas("title", "Eight taps");
      var second = app.getSongDatabase().getSongDatas("title", "Second song");
      if (data.length != 1 || second.length != 1)
        throw new IllegalStateException("fixture index");
      var tracks =
          new ContainerBar("Seven", new Bar[] {new SongBar(data[0]), new SongBar(second[0])});
      DirectoryBar folder = new ContainerBar("Folder", new Bar[] {tracks});
      if (first.has("table")) {
        var absent = new SongData();
        absent.setTitle("Z \u661f\u7a7a - A long multilingual title across " +
                        "the entire selection bar");
        absent.setMd5("0123456789abcdef0123456789abcdef");
        var level = new TableData.TableFolder();
        level.setName("Seven");
        level.setSong(new SongData[] {data[0], absent});
        var table = new TableData();
        table.setName("Folder");
        table.setFolder(new TableData.TableFolder[] {level});
        folder = new TableBar(selector, table, null);
      }
      var root = new ContainerBar("Root", new Bar[] {folder});
      bars.updateBar(root);
      if (!first.has("nav")) {
        bars.updateBar(folder);
        bars.updateBar(tracks);
        bars.setSelected(tracks.getChildren()[0]);
      }
      if (first.has("scored")) {
        var player = app.getPlayerResource().getPlayerData();
        player.setPlaycount(1);
        player.setClear(1);
        player.setEpg(8);
        player.setPlaytime(4);
        var score = new ScoreData();
        score.setClear(5);
        score.setNotes(8);
        score.setCombo(8);
        score.setPlaycount(1);
        score.setClearcount(1);
        score.addJudgeCount(0, true, 8);
        score.setMinbp(0);
        bars.getSelected().setScore(score);
        bars.setSelected(bars.getSelected());
      }
      selector.selectedBarMoved();
      return;
    }
    var res = app.getPlayerResource();
    if (!res.setBMSFile(chart, BMSPlayerMode.PLAY))
      throw new Exception("chart");
    var options = new ReplayData();
    options.randomoption = 2;
    options.randomoptionseed = first.getInt("seed", 42);
    res.setChartOption(options);
    app.changeState(MainStateType.DECIDE);
    if (scene.equals("decide"))
      return;
    if (first.getBoolean("adjust", false))
      app.getPlayerConfig().getPlayConfig(bms.model.Mode.BEAT_7K).getPlayconfig().setLanecover(.3f);
    app.changeState(MainStateType.PLAY);
    while (!res.mediaLoadFinished()) Thread.sleep(5);
    System.err.println("MARGIN " + res.getMarginTime());
    for (String line : Files.readAllLines(Path.of("/tests/presses.txt"))) {
      String[] pair = line.split(" ");
      presses.add(new long[] {
          Long.parseLong(pair[0]), Long.parseLong(pair[1]) + 1000 * res.getMarginTime()});
      if (fail)
        break;
    }
    if (res.getMarginTime() != 500)
      throw new IllegalStateException("chart lead-in");
    if (scene.equals("result") || fail) {
      tick(0);
      tick(3501000);
      tick(4702000);
    }
    if (scene.equals("result")) {
      for (int t = 4712; t <= 25000 && app.getCurrentState() instanceof BMSPlayer; t += 50)
        tick(t * 1000L);
      app.getInputProcessor().resetAllKeyState();
      if (res.getScoreData().getExscore() != (fail ? 2 : 8))
        throw new IllegalStateException("unexpected score");
      System.err.println(
          "SCORE " + res.getScoreData().getExscore() + " " + res.getScoreData().getClear());
    }
  }
  @Override
  public void render() {
    try {
      var run = new JsonReader().parse(Files.readString(Path.of("/work/run.json")));
      setup(run);
      for (JsonValue f : run.get("frames")) {
        var name = f.getString("name");
        long time = f.getLong("ms") * 1000;
        long previous = us;
        us = time;
        app.getTimer().update();
        var input = app.getInputProcessor();
        if (scene.equals("result") && name.equals("graph-503"))
          input.setKeyState(5, false, time);
        if (scene.equals("select")) {
          var selector = (MusicSelector) app.getCurrentState();
          var bars = selector.getBarManager();
          switch (f.getString("nav", "")) {
            case "open" -> bars.updateBar((DirectoryBar) bars.getSelected());
            case "back" -> bars.close();
          }
          if (run.get("frames").child.has("table") && f.has("nav")) {
            var loader = (Thread) field(bars, bars.getClass(), "loader");
            loader.join(5000);
            if (loader.isAlive())
              throw new IllegalStateException("table load timed out");
          }
          if (f.has("step"))
            bars.move(f.getInt("step") > 0);
          if (f.has("step") || f.has("nav"))
            selector.selectedBarMoved();
          if (f.has("art")) {
            var art = new com.badlogic.gdx.graphics.Pixmap(
                1, 1, com.badlogic.gdx.graphics.Pixmap.Format.RGBA8888);
            art.drawPixel(0, 0, 0x225588ff);
            ((SongBar) bars.getSelected()).setStagefile(art);
            selector.loadSelectedSongImages();
          }
          System.err.println("SELECT " + name + " " + bars.getSelected().getTitle());
          app.getPlayerResource().getPlayerConfig().setJudgetiming(f.getInt("offset", 0));
          int panel = f.getInt("panel", 0);
          input.startChanged(panel == 1 || panel == 3);
          input.setSelectPressed(panel >= 2);
          selector.setPanelState(panel);
        }
        if (f.getBoolean("adjust", false))
          input.startChanged(true);
        switch (f.getString("press", "")) {
          case "cancel" -> {
            input.startChanged(true);
            input.setSelectPressed(true);
          }
          case "skip", "exit" -> input.setKeyState(0, true, time);
          case "retry" -> input.setKeyState(6, true, time);
          case "reroll" -> {
            app.getPlayerResource().getChartOption().randomoptionseed = 43;
            input.setKeyState(4, true, time);
          }
          case "graph" -> input.setKeyState(5, true, time);
        }
        us = previous;
        tick(time);
        save(name, f.next == null ? f.getString("command", "") : "", time);
      }
      System.exit(0);
    } catch (Throwable e) {
      e.printStackTrace();
      System.exit(2);
    }
  }
}
