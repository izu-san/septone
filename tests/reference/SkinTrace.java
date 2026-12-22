import bms.player.beatoraja.skin.SkinObject;
import bms.player.beatoraja.skin.Skin.SkinObjectRenderer;
import bms.player.beatoraja.skin.property.TimerProperty;

public class SkinTrace extends SkinObject {
    public void draw(SkinObjectRenderer renderer) {}
    public void dispose() {}

    void key(int t, int x, int alpha, int acc, int loop) {
        setDestination(t, x, 0, 10, 20, acc, alpha, 255, 255, 255,
                       0, 0, 0, 0, loop, (TimerProperty)null, new int[0]);
    }

    public static void main(String[] args) {
        for (int loop : new int[]{-1, 0, 5, 10, 15}) {
            var obj = new SkinTrace();
            if (loop == -1) {
                obj.key(10, 0, 55, 1, loop);
                obj.key(20, 40, 255, 1, loop);
            } else {
                obj.key(0, 0, 255, 0, loop);
                obj.key(10, 10, 255, 0, loop);
            }
            for (int t : new int[]{0, 9, 10, 11, 15, 16, 20, 21}) {
                obj.prepare(t, null);
                System.out.printf("%d %d %s%n", loop, t, obj.draw
                    ? Math.round(obj.region.x) + " " + Math.round(255 * obj.color.a) : "hidden");
            }
        }
    }
}
