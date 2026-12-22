import bms.model.*;
import bms.player.beatoraja.ScoreData;
import bms.player.beatoraja.pattern.PatternModifier.AssistLevel;
import bms.player.beatoraja.pattern.LaneShuffleModifier.LaneRandomShuffleModifier;
import bms.player.beatoraja.play.*;
import bms.player.beatoraja.play.JudgeProperty.NoteType;
import java.nio.file.Path;
import java.util.Locale;
import java.util.Scanner;

// Offline probe for isolated taps only. Each lane has exactly one press.
public class Trace {
    public static void main(String[] args) throws Exception {
        Path path = Path.of(args[0]);
        var model = ChartDecoder.getDecoder(path).decode(path);
        if (model.getMode() != Mode.BEAT_7K) throw new IllegalArgumentException();
        BMSPlayerRule.validate(model);
        var shuffle = new LaneRandomShuffleModifier(0, false);
        shuffle.setSeed(42);
        shuffle.modify(model);
        var rule = JudgeProperty.SEVENKEYS;
        var window = new JudgeProperty.JudgeWindow(rule, model.getJudgerank(), new int[]{100,100,100});
        var gauge = new GrooveGauge(model, GrooveGauge.NORMAL, GaugeProperty.SEVENKEYS);
        var score = new ScoreData(model.getMode());
        System.out.printf(Locale.ROOT, "%d %.1f %s%n", model.getJudgerank(), model.getTotal(),
                shuffle.getAssistLevel() == AssistLevel.NONE ? "NONE" : "ASSIST");
        int combo = 0;
        try (var input = new Scanner(Path.of(args[1]))) {
            for (var line : model.getAllTimeLines()) {
                for (int lane = 0; lane < 8; lane++) {
                    var note = line.getNote(lane);
                    if (note == null) continue;
                    if (!(note instanceof NormalNote) || input.nextInt() != lane)
                        throw new IllegalArgumentException("Expected one matching tap per note");
                    long press = input.nextLong();
                    long offset = note.getMicroTime() - press;
                    int grade = window.getJudge(lane == 7 ? NoteType.SCRATCH : NoteType.NOTE, offset);
                    if (grade > 3) throw new IllegalArgumentException("Outside BAD");
                    score.addJudgeCount(grade, offset >= 0, 1);
                    combo = rule.combo[grade] ? combo + 1 : 0;
                    gauge.update(grade);
                    System.out.printf(Locale.ROOT, "%d %d %d %d %d %d %d%n", lane, press, offset, grade,
                            combo, score.getExscore(), Math.round(gauge.getValue() * 100));
                }
            }
            if (input.hasNext()) throw new IllegalArgumentException("Unused input");
        }
    }
}
