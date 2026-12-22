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
        var button = new SkinTrace();
        button.key(0, 0, 255, 0, 0);
        button.prepare(0, null);
        int[] value = {0};
        button.setClickevent((state, n, ignored) -> value[0] = n);
        for (int type = 0; type < 4; type++) {
            button.setClickeventType(type);
            for (int side = 0; side <= 1; side++) {
                for (int[] hit : new int[][]{{0,0}, {5,10}, {10,20}, {11,22}, {5,0}, {0,15}}) {
                    value[0] = 0;
                    button.mousePressed(null, side, hit[0], hit[1]);
                    System.out.printf("click %d %d %d %d %d%n", type, side, hit[0], hit[1], value[0]);
                }
            }
        }
    }
}
