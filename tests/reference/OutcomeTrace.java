package bms.player.beatoraja.play;

import bms.model.BMSModel;
import bms.player.beatoraja.PlayerConfig;
import java.nio.file.*;
import java.util.Scanner;
import static org.mockito.Mockito.*;

public class OutcomeTrace {
    static void windows() {
        for (int rate : new int[]{100, 400}) {
            for (var type : JudgeProperty.NoteType.values()) {
                int[] rates = {rate, rate, 100};
                var rule = JudgeProperty.SEVENKEYS;
                var base = new JudgeProperty.JudgeWindow(rule, 100, rates);
                System.out.print(rate + " " + type);
                for (boolean early : new boolean[]{false, true}) {
                    for (int i = 0; i < 4; i++) {
                        long edge = base.getTime(type, i, early);
                        for (int rank = 25; rank <= 125; rank++) {
                            var w = new JudgeProperty.JudgeWindow(rule, rank, rates);
                            if (w.getTime(type, i, early) != edge * rank / 100)
                                throw new AssertionError();
                        }
                        System.out.print(" " + edge);
                    }
                }
                System.out.println();
            }
        }
    }

    static void gauges() {
        var model = mock(BMSModel.class);
        when(model.getTotalNotes()).thenReturn(24);
        var config = new PlayerConfig();
        for (boolean drain : new boolean[]{true, false}) {
            double[] totals = drain
                    ? new double[]{0.01, 159.99, 160, 160.01, 161.79, 161.8, 161.81, 240, 1000000}
                    : new double[]{240};
            for (double total : totals) {
                when(model.getTotal()).thenReturn(total);
                System.out.println(total);
                for (int selected = 0; selected < 6; selected++) {
                    config.setGauge(selected);
                    for (int shift = 0; shift < 5; shift++) {
                        config.setGaugeAutoShift(shift);
                        for (int bottom = 0; bottom < 6; bottom++) {
                            config.setBottomShiftableGauge(bottom);
                            var gauge = new GrooveGauge(model, selected, GaugeProperty.SEVENKEYS);
                            StringBuilder active = new StringBuilder();
                            boolean stopped = false;
                            for (int i = 0; i < 24; i++) {
                                gauge.update(i == 0 ? 3 : i < 4 ? i - 1 : drain && i < 20 ? 4 : 0);
                                if (selected == 0 && shift == 0 && bottom == 0) {
                                    for (int g = 0; g < 6; g++)
                                        System.out.print(Float.floatToIntBits(gauge.getValue(g)) + " ");
                                    System.out.println(".");
                                }
                                stopped = BMSPlayer.updateGaugeAutoShift(gauge, config, gauge.isFailed());
                                active.append(gauge.getType());
                                if (stopped) break;
                            }
                            int lamp = gauge.isQualified() ? gauge.getClearType().id : 1;
                            System.out.print(active + "/" + (stopped ? 1 : 0) + "/" + lamp);
                            System.out.print(bottom == 5 ? "\n" : " ");
                        }
                    }
                }
            }
        }
    }

    static void buttons() throws Exception {
        for (String line : Files.readAllLines(Path.of("buttons.txt"))) {
            var input = new Scanner(line);
            boolean widened = input.nextInt() == 1;
            var run = new ChargeTrace(Path.of(widened ? "widened.bms" : "outcomes.bms"), widened);
            run.gauge.setType(input.nextInt());
            while (input.hasNext()) {
                long time = input.nextLong();
                int[] buttons = {input.nextInt(), input.nextInt()};
                for (int b : buttons) if (b != 0) run.down[Math.abs(b)-1] = b > 0;
                var judge = run.judge;
                judge.advancePassing(time);
                for (int b : buttons) if (b != 0)
                    judge.processKeyEvent(Math.abs(b)-1, time, b > 0, time);
                judge.finishTime(time);
                System.out.print(time);
                for (int i = 0; i < 6; i++) System.out.print(" " + judge.getJudgeCount(i));
                System.out.println(" " + judge.getCombo() + " " + judge.getScoreData().getExscore()
                        + " " + Math.round(run.gauge.getValue()*100) + " "
                        + (BMSPlayer.updateGaugeAutoShift(run.gauge, new PlayerConfig(), run.gauge.isFailed()) ? 1 : 0));
            }
        }
    }

    public static void main(String[] args) throws Exception {
        windows();
        gauges();
        buttons();
    }
}
