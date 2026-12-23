package bms.player.beatoraja.play;

import bms.model.*;
import static org.mockito.Mockito.*;
import java.nio.file.Path;
import bms.player.beatoraja.pattern.*;

public class EventTrace {
    public static void main(String[] args) throws Exception {
        var path = Path.of(args[0]);
        var model = new ChargeTrace(path).model;
        for (var t : model.getAllTimeLines()) {
            if (t.getNote(1) instanceof MineNote m)
                System.out.println(t.getMicroTime()+" "+m.getDamage()+" "+t.getBPM()+" "+
                    t.getMicroStop()+" "+t.getScroll()+" "+model.getWavList()[t.getHiddenNote(0).getWav()]);
            if (t.getNote(6) != null) System.out.println(t.getMicroTime());
        }
        for (int start : new int[]{1000000, 800000, -1}) {
            var run = new ChargeTrace(path);
            doAnswer(call -> {
                Note note = call.getArgument(0);
                System.out.println(run.model.getWavList()[note.getWav()]);
                return null;
            }).when(run.judge.keysound).play(any(Note.class), anyFloat(), anyInt());
            run.edge(100000, 0, true);
            run.edge(110000, 0, false);
            if (start >= 0) run.edge(start, 1, true);
            run.edge(1000001, 0, true);
            System.out.println(start+" "+run.gauge.getValue());
        }
        new MineNoteModifier().modify(model);
        new ScrollSpeedModifier().modify(model);
        for (var t : model.getAllTimeLines())
            if (t.getMicroTime() == 1000000)
                System.out.println(t.getNote(1)+" "+t.getBPM()+" "+t.getMicroStop()+" "+t.getScroll());
    }
}
