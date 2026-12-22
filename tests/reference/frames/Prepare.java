import bms.player.beatoraja.skin.SkinObject;
import bms.player.beatoraja.skin.Skin.SkinObjectRenderer;
import bms.player.beatoraja.skin.property.TimerProperty;
import java.io.BufferedReader;
import java.io.InputStreamReader;

// One independent destination per row. Never read native object output.
public class Prepare extends SkinObject {
    public void draw(SkinObjectRenderer renderer) {}
    public void dispose() {}

    public static void main(String[] args) throws Exception {
        var input = new BufferedReader(new InputStreamReader(System.in));
        for (String row; (row = input.readLine()) != null;) {
            String[] fields = row.split("\t");
            int[] n = new int[fields.length];
            for (int i = 8; i < fields.length; ++i)
                n[i] = (int)Double.parseDouble(fields[i]);
            var obj = new Prepare();
            for (int i = 10; i < n.length; i += 10)
                obj.setDestination(n[i], Float.parseFloat(fields[i+1]), Float.parseFloat(fields[i+2]),
                    Float.parseFloat(fields[i+3]), Float.parseFloat(fields[i+4]), n[i+5],
                    n[i+6], n[i+7], n[i+8], n[i+9], 0, 0, 0, 0, n[9],
                    (TimerProperty)null, new int[0]);
            obj.prepare(n[8], null);
            if (!obj.draw || obj.color.a <= 0) {
                System.out.println("-");
                continue;
            }
            var r = obj.region;
            var c = obj.color;
            System.out.println(r.x+" "+r.y+" "+r.width+" "+r.height+" "+
                Math.round(c.r*255)+" "+Math.round(c.g*255)+" "+
                Math.round(c.b*255)+" "+Math.round(c.a*255));
        }
    }
}
