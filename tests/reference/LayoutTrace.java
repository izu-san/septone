import bms.model.*;
import bms.player.beatoraja.PlayerConfig;
import bms.player.beatoraja.pattern.*;
import java.nio.file.Path;

public class LayoutTrace {
    public static void main(String[] args) {
        for (int branch : new int[]{0, 1})
            for (long seed : new long[]{0, 42, 5489, 4294967295L})
                for (int flags : new int[]{0, 8, 64, 72})
                    for (int mode = 0; mode < 10; mode++) {
                        var path = Path.of("layout.bms");
                        var info = new ChartInformation(path, 0, new int[]{branch + 1});
                        var model = ChartDecoder.getDecoder(path).decode(info);
                        int level = 0;
                        if ((flags & 8) != 0) {
                            var legacy = new LongNoteModifier();
                            legacy.modify(model);
                            if (legacy.getAssistLevel() == PatternModifier.AssistLevel.ASSIST) level = 2;
                        }
                        if ((flags & 64) != 0) {
                            var remove = new MineNoteModifier();
                            remove.modify(model);
                            if (remove.getAssistLevel() == PatternModifier.AssistLevel.LIGHT_ASSIST)
                                level = Math.max(level, 1);
                        }
                        var mod = PatternModifier.create(mode, 0, model.getMode(), new PlayerConfig());
                        mod.setSeed(seed);
                        mod.modify(model);
                        if (mod.getAssistLevel() == PatternModifier.AssistLevel.LIGHT_ASSIST)
                            level = Math.max(level, 1);
                        var lanes = new int[13];
                        java.util.Arrays.fill(lanes, -1);
                        for (var row : model.getAllTimeLines())
                            for (int i = 0; i < 8; i++) {
                                var note = row.getNote(i);
                                if (row.getHiddenNote(i) != null) lanes[10] = i;
                                if (note instanceof MineNote) {
                                    lanes[11] = i;
                                    continue;
                                }
                                if (note instanceof LongNote tail && tail.isEnd()) lanes[12] = i;
                                if (note != null && !(note instanceof LongNote hold && hold.isEnd())) {
                                    int id = note.getWav();
                                    lanes[id] = i;
                                }
                            }
                        System.out.printf("%d %d %d %d %d", branch, seed, flags, mode, level);
                        for (int lane : lanes) System.out.print(" " + lane);
                        System.out.println();
                    }
    }
}
