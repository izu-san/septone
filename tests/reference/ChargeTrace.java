import bms.model.*;
import bms.player.beatoraja.ScoreData;
import bms.player.beatoraja.play.*;
import bms.player.beatoraja.play.JudgeProperty.NoteType;
import java.nio.file.Path;

// Offline oracle for the explicit endpoint and tick schedules in README.md.
public class ChargeTrace {
    public static void main(String[] args) {
        var path = Path.of(args[0]);
        var model = ChartDecoder.getDecoder(path).decode(path);
        BMSPlayerRule.validate(model);
        var rule = JudgeProperty.SEVENKEYS;
        var window = new JudgeProperty.JudgeWindow(rule, model.getJudgerank(), new int[]{100,100,100});
        System.out.println(model.getTotalNotes() + " " + model.getTotal());
        for (var line : model.getAllTimeLines())
            for (int lane = 0; lane < 8; lane++)
                if (line.getNote(lane) instanceof LongNote n)
                    System.out.println(lane + " " + n.getMicroTime() + " " + n.getType());
        for (int release : new int[]{1500000, 750001, 1670000}) {
            for (int reverse : new int[]{3400000, 3680000, 3800000}) {
                var gauge = new GrooveGauge(model, GrooveGauge.NORMAL, GaugeProperty.SEVENKEYS);
                var score = new ScoreData(model.getMode());
                int combo = 0, bp = 0;
                int[] offsets = {0,1500000-release,0,3500000-reverse,0};
                NoteType[] types = {NoteType.NOTE,NoteType.LONGNOTE_END,NoteType.SCRATCH,
                                    NoteType.LONGSCRATCH_END,NoteType.NOTE};
                System.out.print(release + " " + reverse);
                for (int i = 0; i < types.length; i++) {
                    if (args[0].startsWith("charge.") && (i == 1 || i == 3))
                        for (int j = 0; j < (i == 1 && release == 750001 ? 1 : 4); j++)
                            gauge.update(1, .5f);
                    if (args[0].startsWith("charge.") && i == 2 && release == 750001) gauge.update(3, .5f);
                    int grade = window.getJudge(types[i], offsets[i]);
                    score.addJudgeCount(grade, offsets[i] >= 0, 1);
                    combo = rule.combo[grade] ? combo + 1 : 0;
                    if (grade >= 3) bp++;
                    gauge.update(grade);
                    System.out.print(" " + grade + "/" + combo + "/" + score.getExscore()
                            + "/" + bp + "/" + Math.round(gauge.getValue() * 100));
                }
                System.out.println();
            }
        }
    }
}
