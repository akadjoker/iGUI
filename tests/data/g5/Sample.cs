using System;
using System.Collections.Generic;
using static System.Math;
using IO = System.IO;
#nullable enable
#pragma warning disable CS0168 // unused
// From zenc's tests: cs/forms_accepted.cs, cs/verbatim.cs, cs/arrow.cs, cs/boxing.cs, games/physics.cs.
namespace Sim
{
    /// <summary>A point with <see cref="X"/> and Y.</summary>
    /// <param name="x">The first one.</param>
    public struct Vec2 : IEquatable<Vec2>
    {
        public float X, Y;
        public Vec2(float x, float y) { X = x; Y = y; }
        public static Vec2 operator +(Vec2 a, Vec2 b) => new Vec2(a.X + b.X, a.Y + b.Y);
        public static bool operator ==(Vec2 a, Vec2 b) => a.X == b.X && a.Y == b.Y;
        public static bool operator !=(Vec2 a, Vec2 b) => !(a == b);
        public static implicit operator float(Vec2 v) => v.X;
        public float LengthSq => X * X + Y * Y;
        public override string ToString() => $"({X:F2}, {Y:F2})";
        public bool Equals(Vec2 o) => this == o;
    }

    public interface IShape
    {
        float Area();
        string Name { get; }
        (Vec2 min, Vec2 max) Bounds(Vec2 at);
    }

    public record Person(string First, int Age);
    public record struct Pair(int A, int B);

    class Point
    {
        #region fields
        static volatile int v = 0b1011;
        [Obsolete("x")] static int Old() => 0b_1111_0000;
        int count;
        #endregion
        public double X, Y;
        public Point(double x, double y)
        {
            X = x;
            Y = y;
        }
        ~Point() { }
        public int Count
        {
            get => count;
            set => count = value * 2;
        }
        public int Total
        {
            get { return count; }
            set
            {
                count = value;
            }
        }
        public int this[int i] => i * 2;
        public List<Dictionary<string, int>> Table { get; init; } = new();
        [Serializable, NoAlloc]
        [MethodImpl(MethodImplOptions.AggressiveInlining)]
        public static T Max<T>(T a, T b) where T : IComparable<T> => a.CompareTo(b) > 0 ? a : b;
    }

    static class Program
    {
        static string Kind(object o)
        {
            switch (o)
            {
                case int i when i > 10: return "big int " + i;
                case string s: return "string " + s;
                case null: return "null";
                default: return "other " + o;
            }
        }
        static async System.Threading.Tasks.Task Main(string[] args)
        {
            var x = 1;
            int var = 2;
            int value = 3;
            int @if = var + value;
            string map = @"#####
#..@#
#####";
            Console.WriteLine(@"C:\games\save.txt" + " " + @"say ""hi""" + @"" .Length);
            char c = 'a', nl = '\n', q = '\'';
            long big = 0xFF_FFul + 1_000L + 0x1Fu;
            double d = 1.5e-3 + 2d + 3.0f + 4m + .5;
            string s1 = $"v={x,4:D3} {{literal}} {(x > 0 ? "pos" : "neg")} {Kind(x)}";
            string s2 = $@"C:\{map}\{x}
second {x + 1} line";
            string s3 = """
                raw "quoted" text
                """;
            string s4 = $$"""
                {"name": "{{x}}", "n": {{x * 2}}}
                """;
            string s5 = $"outer {$"inner {x}"} done";
            string s6 = $"hole {@"verbatim
inside"} end";
            bool b = x is not null and > 0 or < -5;
            var p = new Person("A", 3) with { Age = 4 };
            Console.WriteLine(nameof(Main) + p);
            await System.Threading.Tasks.Task.Delay(1);
            var evens = from n in new[] { 1, 2, 3 } where n % 2 == 0 select n;
            int Sq(int k) => k * k;
            static int Add(int a, int b)
            {
                return a + b;
            }
            /* a comment
               over lines */ Console.WriteLine(Sq(Add(1, 2)) + big + d + c + nl + q + b);
        }
    }
}
