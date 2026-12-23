package bms.player.beatoraja.play;

import bms.model.*;
import bms.player.beatoraja.*;
import bms.player.beatoraja.input.BMSPlayerInputProcessor;
import java.nio.file.Path;
import static org.mockito.Mockito.*;

// Offline only. Keep the real chart, judgment manager, score and gauge.
public class ChargeTrace {
    final boolean[] down = new boolean[9];
    final JudgeManager judge;
    final GrooveGauge gauge;
    final BMSModel model;
    long now;
    int passed;

    static void inject(BMSPlayer player, String name, Object value) throws Exception {
        var field = MainState.class.getField(name);
        field.setAccessible(true);
        field.set(player, value);
    }

    ChargeTrace(Path path) throws Exception {
        this(path, false);
    }

    ChargeTrace(Path path, boolean widened) throws Exception {
        model = ChartDecoder.getDecoder(path).decode(path);
        BMSPlayerRule.validate(model);
        gauge = new GrooveGauge(model, GrooveGauge.NORMAL, GaugeProperty.SEVENKEYS);
        var player = mock(BMSPlayer.class);
        var controller = mock(MainController.class, RETURNS_DEEP_STUBS);
        var resource = mock(PlayerResource.class);
        var input = mock(BMSPlayerInputProcessor.class);
        when(input.getJudgeKeyState(anyInt())).thenAnswer(i -> down[(int)i.getArgument(0)]);
        when(controller.getInputProcessor()).thenReturn(input);
        inject(player, "main", controller);
        inject(player, "resource", resource);
        inject(player, "timer", mock(TimerManager.class));
        when(player.getGauge()).thenReturn(gauge);
        when(player.getLaneProperty()).thenReturn(new LaneProperty(model.getMode()));
        when(player.getKeyinput()).thenReturn(mock(KeyInputProccessor.class));
        when(resource.getOriginalMode()).thenReturn(model.getMode());
        when(resource.getConfig()).thenReturn(mock(Config.class, RETURNS_DEEP_STUBS));
        var config = new PlayerConfig();
        config.setCustomJudge(widened);
        when(resource.getPlayerConfig()).thenReturn(config);
        when(resource.getPlayMode()).thenReturn(BMSPlayerMode.PLAY);
        when(resource.getConstraint()).thenReturn(new CourseData.CourseDataConstraint[0]);
        judge = new JudgeManager(player);
        var field = AbstractJudgeManager.class.getDeclaredField("scoringGauge");
        field.setAccessible(true);
        field.set(judge, gauge);
        judge.init(model, resource);
    }

    void step(long time, int key, boolean press) {
        now = time;
        if (key >= 0) down[key] = press;
        judge.advancePassing(time);
        if (key >= 0) judge.processKeyEvent(key, time, press, time);
        judge.finishTime(time);
        while (judge.getScoreData().getPassnotes() > passed) {
            passed++;
            int bp = judge.getJudgeCount(3) + judge.getJudgeCount(4) + judge.getJudgeCount(5);
            System.out.print(" " + judge.getGhost()[passed-1] + "/" + judge.getCombo()
                    + "/" + judge.getScoreData().getExscore() + "/" + bp
                    + "/" + Math.round(gauge.getValue() * 100));
        }
    }

    void edge(long time, int key, boolean press) {
        while (now + 10000 < time) step(now + 10000, -1, false);
        if (now < time - 1) step(time - 1, -1, false);
        step(time, key, press);
    }

    public static void main(String[] args) throws Exception {
        var path = Path.of(args[0]);
        var model = new ChargeTrace(path).model;
        System.out.println(model.getTotalNotes() + " " + model.getTotal());
        for (var line : model.getAllTimeLines())
            for (int lane = 0; lane < 8; lane++)
                if (line.getNote(lane) instanceof LongNote n)
                    System.out.println(lane + " " + n.getMicroTime() + " " + n.getType());
        for (int release : new int[]{1500000, 750001, 1670000}) {
            for (int reverse : new int[]{3400000, 3680000, 3800000}) {
                var run = new ChargeTrace(path);
                System.out.print(release + " " + reverse);
                run.edge(500000, 0, true);
                run.edge(release, 0, false);
                if (release == 750001) run.edge(1200002, 0, true);
                run.edge(2500000, 7, true);
                run.edge(reverse, 8, true);
                run.edge(4000000, 6, true);
                System.out.println();
            }
        }
    }
}
