package demo.shapes;

import java.util.List;
import java.util.function.Function;
import static java.lang.Math.*;

/**
 * Shapes and their areas.
 * @param <T> the kind, see {@link Shape}
 * @author nobody <b>bold</b>
 */
public sealed interface Shape permits Circle, Square, Shape.Empty {
    double area();
    record Empty() implements Shape {
        public double area() { return 0; }
    }
}

record Circle(double r) implements Shape {
    Circle {
        if (r < 0) throw new IllegalArgumentException("r");
    }
    @Override
    public double area() { return PI * r * r; }
}

non-sealed class Square implements Shape {
    private final double side;
    Square(double side) { this.side = side; }
    @Override public double area() { return side * side; }
}

@FunctionalInterface
@interface Tag {
    String value() default "";
}

enum Op {
    PLUS("+") { int apply(int a, int b) { return a + b; } },
    TIMES("*") { int apply(int a, int b) { return a * b; } };
    private final String symbol;
    Op(String symbol) { this.symbol = symbol; }
    abstract int apply(int a, int b);
}

public class Sample {
    static final long BIG = 0xFFFF_FFFFL + 1_000_000L + 0b1010;
    static final double D = 1.5e-3 + 2d + 3.0f + .5 + 0x1.8p1;

    @SuppressWarnings({"unchecked", "rawtypes"})
    public static <T extends Comparable<T>> T max(List<? extends T> xs) {
        T best = null;
        for (T x : xs) if (best == null || x.compareTo(best) > 0) best = x;
        return best;
    }

    static String describe(Object o) {
        return switch (o) {
            case Circle c when c.r() > 10 -> "big circle";
            case Circle c -> "circle";
            case Integer i -> {
                yield "int " + i;
            }
            default -> "other";
        };
    }

    class Inner {
        int var = 1;
        int yield = 2;
        int record = 3;
    }

    public static void main(String[] args) throws Exception {
        var list = List.of(1, 2, 3);
        String text = """
            Hello, "world"
              with \""" inside
            """;
        char c = 'x', nl = '\n';
        Function<Integer, Integer> sq = x -> x * x;
        /* a block
           comment */ System.out.println(max(list) + text + c + nl + sq.apply(3) + describe(list));
    }
}
